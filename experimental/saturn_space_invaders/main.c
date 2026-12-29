/*
** Space Invaders for the Sega Saturn (Jo Engine), same game as the SDL2 version.
**
** The SDL2 version runs in 640x480, the Saturn in 320x240: all the sizes, positions and speeds are halved.
** The coordinates are in pixels from the top left corner of the screen, as with SDL.
** The SH-2 has no FPU: no float here, the positions with a fraction are jo_fixed (16.16).
*/
#include <jo/jo.h>

#define FPS                     60
/* Speed in pixels per second to pixels per frame (computed by the compiler) */
#define SPEED(PIXELS)           JO_FLOAT_TO_FIXED((PIXELS) / (float)FPS)

#define SPLASH_FRAMES           (2 * FPS)

#define ENEMY_COLUMNS           10
#define ENEMY_ROWS              4
#define MAX_ENEMIES             (ENEMY_COLUMNS * ENEMY_ROWS)
#define ENEMY_SIZE              16
#define ENEMY_SPACING           20
#define ENEMY_FRAMES            4
#define ENEMY_FRAME_TIME        (FPS / 15)
#define ENEMY_SPEED             SPEED(75)
/* The 40 enemies move together: from their start position, they go back and forth between these offsets */
#define FORMATION_MIN           ENEMY_SIZE
#define FORMATION_MAX           (JO_TV_WIDTH - ENEMY_SIZE - (ENEMY_COLUMNS + 1) * ENEMY_SPACING - ENEMY_SPACING)

#define MAX_BULLETS             50
#define BULLET_WIDTH            3
#define BULLET_HEIGHT           18
#define MAX_ENEMY_BULLETS       100
#define ENEMY_BULLET_SIZE       5
#define BULLET_SPEED            SPEED(175)

#define PLAYER_WIDTH            14
#define PLAYER_HEIGHT           11
#define PLAYER_Y                (JO_TV_HEIGHT - 30 - PLAYER_HEIGHT / 2)
#define PLAYER_START_X          jo_int2fixed((JO_TV_WIDTH - PLAYER_WIDTH) / 2)
#define PLAYER_MAX_X            jo_int2fixed(JO_TV_WIDTH - PLAYER_WIDTH)
#define PLAYER_SPEED            SPEED(125)

#define MAX_EXPLOSIONS          16
#define EXPLOSION_SIZE          64
#define EXPLOSION_FRAMES        16
#define EXPLOSION_FRAME_TIME    (FPS / 30)

#define SCORE_DIGITS            4
#define SCORE_X                 (JO_TV_WIDTH - 10 - SCORE_DIGITS * 8)
#define SCORE_Y                 10

/* The track 1 is the data of the game: track1.wav is the track 2 of the CD (see game.cue) */
#define MUSIC_TRACK             2

/* Depth of the sprites: the smaller ones are in front */
enum
{
    Z_SCORE = 100,
    Z_MESSAGE,
    Z_PLAYER,
    Z_ENEMY_BULLET,
    Z_BULLET,
    Z_ENEMY,
    Z_EXPLOSION
};

/* One channel per sound: a new shot doesn't cut an explosion */
enum
{
    CHANNEL_EXPLOSION,
    CHANNEL_BLASTER,
    CHANNEL_PUSHER
};

typedef struct
{
    bool        alive;
    int         start_x;
    int         y;
    int         shoot_timer;    /* frames since the last shot */
    int         shoot_time;     /* frames between 2 shots */
}               enemy_t;

/* Fixed tables instead of malloc() and free() during the game */
typedef struct
{
    bool        used;
    int         x;
    jo_fixed    y;
}               bullet_t;

typedef struct
{
    bool        used;
    int         x;
    int         y;
    int         timer;
}               explosion_t;

static enemy_t      enemies[MAX_ENEMIES];
static bullet_t     bullets[MAX_BULLETS];
static bullet_t     enemy_bullets[MAX_ENEMY_BULLETS];
static explosion_t  explosions[MAX_EXPLOSIONS];

static int          enemies_left;
static jo_fixed     formation_x;
static bool         formation_goes_left;
static int          animation_timer;

static jo_fixed     player_x;
static bool         player_alive;
static int          score;
static int          splash_timer = 0;
static bool         game_started = false;

static jo_img       space_img;
static int          enemy_sprite;
static int          explosion_sprite;
static int          player_sprite;
static int          bullet_sprite;
static int          enemy_bullet_sprite;
static int          win_sprite;
static int          gameover_sprite;
static int          score_sprite;
static int          digit_sprite;

static jo_sound     blaster;
static jo_sound     pusher;
static jo_sound     boom;

/*
** Assets
*/

static int          load_sprite(const char * const filename)
{
    return jo_sprite_add_tga(JO_ROOT_DIR, filename, JO_COLOR_Transparent);
}

/* The frames of an animation, side by side in the picture. Returns the first one, the others follow */
static int          load_frames(const char * const filename, const int width, const int height, const int count)
{
    jo_tile         tiles[EXPLOSION_FRAMES];
    int             i;

    for (i = 0; i < count; ++i)
    {
        tiles[i].x = i * width;
        tiles[i].y = 0;
        tiles[i].width = width;
        tiles[i].height = height;
    }
    return jo_sprite_add_tga_tileset(JO_ROOT_DIR, filename, JO_COLOR_Transparent, tiles, count);
}

static void         load_assets(void)
{
    /* The full screen pictures go to the VDP2: as sprites, 3 of them already fill the memory of the VDP1 */
    jo_set_background_tga(JO_ROOT_DIR, "SPLASH.TGA", JO_COLOR_Transparent);
    space_img.data = JO_NULL;
    jo_tga_loader(&space_img, JO_ROOT_DIR, "BG.TGA", JO_COLOR_Transparent);

    enemy_sprite = load_frames("INVADERS.TGA", ENEMY_SIZE, ENEMY_SIZE, ENEMY_FRAMES);
    explosion_sprite = load_frames("BOOM.TGA", EXPLOSION_SIZE, EXPLOSION_SIZE, EXPLOSION_FRAMES);
    digit_sprite = load_frames("DIGITS.TGA", 8, 12, 10);
    score_sprite = load_sprite("SCORE.TGA");
    player_sprite = load_sprite("SHIP.TGA");
    bullet_sprite = load_sprite("SHOT.TGA");
    enemy_bullet_sprite = load_sprite("ESHOT.TGA");
    win_sprite = load_sprite("WINUI.TGA");
    gameover_sprite = load_sprite("OVERUI.TGA");

    jo_audio_load_wav("BLASTER.WAV", &blaster);
    jo_audio_load_wav("PUSHER.WAV", &pusher);
    jo_audio_load_wav("BOOM.WAV", &boom);
}

/*
** Bullets (player and enemies)
*/

static void         add_bullet(bullet_t * const list, const int max, const int x, const int y)
{
    int             i;

    for (i = 0; i < max; ++i)
    {
        if (list[i].used)
            continue;
        list[i].used = true;
        list[i].x = x;
        list[i].y = jo_int2fixed(y);
        return;
    }
}

static void         move_bullets(bullet_t * const list, const int max, const jo_fixed speed)
{
    int             i;
    int             y;

    for (i = 0; i < max; ++i)
    {
        if (!list[i].used)
            continue;
        list[i].y += speed;
        y = jo_fixed2int(list[i].y);
        if (y <= 0 || y >= JO_TV_HEIGHT - ENEMY_BULLET_SIZE)
            list[i].used = false;
    }
}

static void         draw_bullets(const bullet_t * const list, const int max, const int sprite, const int z)
{
    int             i;

    for (i = 0; i < max; ++i)
        if (list[i].used)
            jo_sprite_draw3D2(sprite, list[i].x, jo_fixed2int(list[i].y), z);
}

/*
** Enemies
*/

static __jo_force_inline int    enemy_x(const enemy_t * const enemy)
{
    return enemy->start_x + jo_fixed2int(formation_x);
}

static void         init_enemies(void)
{
    int             i;

    for (i = 0; i < MAX_ENEMIES; ++i)
    {
        enemies[i].alive = true;
        enemies[i].start_x = (i % ENEMY_COLUMNS + 1) * ENEMY_SPACING;
        enemies[i].y = (i / ENEMY_COLUMNS + 1) * ENEMY_SPACING;
        enemies[i].shoot_timer = 0;
        enemies[i].shoot_time = jo_random_range(3, 19) * FPS;
    }
    enemies_left = MAX_ENEMIES;
    formation_x = 0;
    formation_goes_left = false;
    animation_timer = 0;
}

static void         update_enemies(void)
{
    int             i;

    if (++animation_timer >= ENEMY_FRAMES * ENEMY_FRAME_TIME)
        animation_timer = 0;

    formation_x += formation_goes_left ? -ENEMY_SPEED : ENEMY_SPEED;
    if (formation_x >= jo_int2fixed(FORMATION_MAX))
        formation_goes_left = true;
    else if (formation_x <= jo_int2fixed(FORMATION_MIN))
        formation_goes_left = false;

    for (i = 0; i < MAX_ENEMIES; ++i)
    {
        if (!enemies[i].alive || ++enemies[i].shoot_timer < enemies[i].shoot_time)
            continue;
        enemies[i].shoot_timer = 0;
        add_bullet(enemy_bullets, MAX_ENEMY_BULLETS, enemy_x(&enemies[i]) + ENEMY_SIZE / 2 - 2, enemies[i].y - 2);
        jo_audio_play_sound_on_channel(&pusher, CHANNEL_PUSHER);
    }
}

static void         draw_enemies(void)
{
    const int       sprite = enemy_sprite + animation_timer / ENEMY_FRAME_TIME;
    int             i;

    for (i = 0; i < MAX_ENEMIES; ++i)
        if (enemies[i].alive)
            jo_sprite_draw3D2(sprite, enemy_x(&enemies[i]), enemies[i].y, Z_ENEMY);
}

/*
** Explosions
*/

static void         add_explosion(const int center_x, const int center_y)
{
    int             i;

    jo_audio_play_sound_on_channel(&boom, CHANNEL_EXPLOSION);
    for (i = 0; i < MAX_EXPLOSIONS; ++i)
    {
        if (explosions[i].used)
            continue;
        explosions[i].used = true;
        explosions[i].x = center_x - EXPLOSION_SIZE / 2;
        explosions[i].y = center_y - EXPLOSION_SIZE / 2;
        explosions[i].timer = 0;
        return;
    }
}

static void         update_explosions(void)
{
    int             i;

    for (i = 0; i < MAX_EXPLOSIONS; ++i)
        if (explosions[i].used && ++explosions[i].timer >= EXPLOSION_FRAMES * EXPLOSION_FRAME_TIME)
            explosions[i].used = false;
}

static void         draw_explosions(void)
{
    int             i;

    for (i = 0; i < MAX_EXPLOSIONS; ++i)
        if (explosions[i].used)
            jo_sprite_draw3D2(explosion_sprite + explosions[i].timer / EXPLOSION_FRAME_TIME,
                              explosions[i].x, explosions[i].y, Z_EXPLOSION);
}

/*
** Player
*/

static void         update_player(void)
{
    if (!player_alive || !jo_is_pad1_available())
        return;
    if (jo_is_pad1_key_pressed(JO_KEY_RIGHT))
        player_x += PLAYER_SPEED;
    else if (jo_is_pad1_key_pressed(JO_KEY_LEFT))
        player_x -= PLAYER_SPEED;
    player_x = JO_CLAMP(player_x, 0, PLAYER_MAX_X);

    if (jo_is_pad1_key_down(JO_KEY_A))
    {
        add_bullet(bullets, MAX_BULLETS, jo_fixed2int(player_x) + PLAYER_WIDTH / 2 - 1, PLAYER_Y);
        jo_audio_play_sound_on_channel(&blaster, CHANNEL_BLASTER);
    }
}

/*
** Rules
*/

static __jo_force_inline bool   intersect(const int x1, const int y1, const int w1, const int h1,
                                          const int x2, const int y2, const int w2, const int h2)
{
    return x1 < x2 + w2 && x2 < x1 + w1 && y1 < y2 + h2 && y2 < y1 + h1;
}

static void         check_bullets(void)
{
    int             i;
    int             e;
    int             y;

    for (i = 0; i < MAX_BULLETS; ++i)
    {
        if (!bullets[i].used)
            continue;
        y = jo_fixed2int(bullets[i].y);
        for (e = 0; e < MAX_ENEMIES; ++e)
        {
            if (!enemies[e].alive || !intersect(bullets[i].x, y, BULLET_WIDTH, BULLET_HEIGHT,
                                                enemy_x(&enemies[e]), enemies[e].y, ENEMY_SIZE, ENEMY_SIZE))
                continue;
            enemies[e].alive = false;
            bullets[i].used = false;
            add_explosion(bullets[i].x, y);
            score += 100;
            --enemies_left;
            break;
        }
    }
}

static void         check_enemy_bullets(void)
{
    const int       x = jo_fixed2int(player_x);
    int             i;

    for (i = 0; i < MAX_ENEMY_BULLETS && player_alive; ++i)
    {
        if (!enemy_bullets[i].used || !intersect(enemy_bullets[i].x, jo_fixed2int(enemy_bullets[i].y),
                                                 ENEMY_BULLET_SIZE, ENEMY_BULLET_SIZE,
                                                 x, PLAYER_Y, PLAYER_WIDTH, PLAYER_HEIGHT))
            continue;
        enemy_bullets[i].used = false;
        player_alive = false;
        add_explosion(x, PLAYER_Y);
    }
}

static void         reset(void)
{
    jo_memset(bullets, 0, sizeof(bullets));
    jo_memset(enemy_bullets, 0, sizeof(enemy_bullets));
    jo_memset(explosions, 0, sizeof(explosions));
    init_enemies();
    player_x = PLAYER_START_X;
    player_alive = true;
    score = 0;
}

static void         draw_message(const int sprite)
{
    jo_sprite_draw3D(sprite, 0, 0, Z_MESSAGE);
}

static void         draw_score(void)
{
    int             value = score;
    int             i;

    jo_sprite_draw3D2(score_sprite, SCORE_X - 48, SCORE_Y, Z_SCORE);
    for (i = SCORE_DIGITS - 1; i >= 0; --i)
    {
        jo_sprite_draw3D2(digit_sprite + value % 10, SCORE_X + i * 8, SCORE_Y, Z_SCORE);
        value /= 10;
    }
}

/*
** Main loop: called once per frame
*/

static bool         update_splash(void)
{
    if (game_started)
        return false;
    if (++splash_timer < SPLASH_FRAMES)
        return true;
    jo_set_background_sprite(&space_img, 0, 0);
    jo_free_img(&space_img);
    /* Once only, and after the last file: reading a file stops the music */
    jo_audio_play_cd_track(MUSIC_TRACK, MUSIC_TRACK, true);
    game_started = true;
    return false;
}

static void         game_loop(void)
{
    if (update_splash())
        return;

    if ((!player_alive || enemies_left <= 0) && jo_is_pad1_available() && jo_is_pad1_key_down(JO_KEY_START))
        reset();

    update_explosions();
    move_bullets(bullets, MAX_BULLETS, -BULLET_SPEED);
    move_bullets(enemy_bullets, MAX_ENEMY_BULLETS, BULLET_SPEED);
    update_enemies();
    update_player();
    check_bullets();
    check_enemy_bullets();

    draw_explosions();
    draw_enemies();
    draw_bullets(bullets, MAX_BULLETS, bullet_sprite, Z_BULLET);
    draw_bullets(enemy_bullets, MAX_ENEMY_BULLETS, enemy_bullet_sprite, Z_ENEMY_BULLET);
    draw_score();
    if (!player_alive)
        draw_message(gameover_sprite);
    else
        jo_sprite_draw3D2(player_sprite, jo_fixed2int(player_x), PLAYER_Y, Z_PLAYER);
    if (enemies_left <= 0)
        draw_message(win_sprite);
}

void                jo_main(void)
{
    jo_core_init(JO_COLOR_Black);
    load_assets();
    reset();
    jo_core_add_callback(game_loop);
    jo_core_run();
}
