/* =====================================================================
   WALLWALKER  -  a maze-adventure game in C + raylib
   ---------------------------------------------------------------------
   One C file, no other code dependencies. The SAME source builds:
     * desktop (Windows / Linux / macOS)        -> see BUILD_NOTES.md
     * Android (via raylib's Android template)   -> see BUILD_NOTES.md

   What is inside (search for the "=== N." section headings):
     1. Settings you can flip           8. Sound (all synthesised in code)
     2. Small helpers + random numbers  8b. Ads / purchases / vibration hooks
     3. Game data tables                9. Effects: particles, shake, toasts
     4. Save file                       10. Game session (rules, timer, rewards)
     5. Maze data + movement rules      11. Drawing: tiles, characters, icons
     6. Solver (proves every maze       12. UI toolkit (buttons, scrolling)
        can be won, no soft-locks)      13. All screens (menu, shop, info...)
     7. Maze generator                  14. Frame loop + main()

   Optional assets (game still runs without them, using built-in fallbacks):
     logo.png  - menu logo            font.ttf - nicer UI font
   Put them where raylib can load them (desktop: next to the exe,
   Android: the project's assets/ folder).
   ===================================================================== */

#include "raylib.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include <stdint.h>

#if defined(__ANDROID__) || defined(PLATFORM_ANDROID)
  #include <pthread.h>
  #include <jni.h>
  #include <android_native_app_glue.h>
  /* raylib 5.5+ exports this; it is declared "weak" so the build never fails if your raylib lacks it
     (then the lifecycle hooks and vibration simply stay off instead of crashing the app). */
  extern struct android_app *GetAndroidApp(void) __attribute__((weak));
  /* The linker flag -Wl,--wrap=android_main (see CMakeLists.txt) routes the app start-up through here, so we get
     hold of the native app object without depending on what raylib exports. */
  static struct android_app *g_ndkApp;
  extern void __real_android_main(struct android_app *app);
  void __wrap_android_main(struct android_app *app) { g_ndkApp = app; __real_android_main(app); }
  static struct android_app *WWApp(void) { return g_ndkApp ? g_ndkApp : (GetAndroidApp ? GetAndroidApp() : NULL); }
#endif

/* progress notes go to Android's Logcat (tag "raylib") - if the game ever crashes, the last "WW:" line
   in Logcat tells exactly where. On desktop they print to the console. */
#define WW_LOG(...) TraceLog(LOG_INFO, __VA_ARGS__)

/* =====================================================================
   === 1. SETTINGS YOU CAN FLIP  (compile-time switches)
   ===================================================================== */

/* Reserve a strip at the bottom of every screen for a banner ad.
   1 = keep the space free, 0 = use the whole screen.                    */
#define WW_RESERVE_BANNER        0      /* banner ads are removed from WallWalker */
#define WW_BANNER_DP             50     /* banner height (standard = 50)   */
#define WW_SHOW_AD_PLACEHOLDER   0      /* draw a dashed "AD" box in that strip so you can see it */

/* Rewarded ads ("watch an ad for a hint / extra attempt").
   1 = a fake 3-second ad is shown so you can test the flow.
   For the real thing set it to 0 and fill in Ads_ShowRewarded() in
   section 8b with your ad SDK call.                                      */
#define WW_SIMULATE_ADS          1
#define WW_SIMULATE_INTERSTITIAL 0      /* 1 = fake full-screen ad every 3rd game */

/* In-app purchases (remove-ads, premium packs). 0 = shown as "coming soon". */
#define WW_IAP_ENABLED           0

/* Vibration on Android needs a tiny JNI call + the VIBRATE permission in
   AndroidManifest.xml (the Android Studio project already has it).      */
#define WW_HAPTICS_JNI           1      /* needs the VIBRATE permission (already in AndroidManifest.xml) */

/* Phone status-bar / camera-notch safety margins (in dp). */
#define WW_SAFE_TOP_DP           8
#define WW_SAFE_BOTTOM_DP        2

#if defined(__ANDROID__) || defined(PLATFORM_ANDROID)
  #define WW_ANDROID 1
#else
  #define WW_ANDROID 0
#endif

#define WW_PI 3.14159265358979f

/* runtime flag (not a compile switch): true while the maze screen itself is showing, so the
   banner strip is freed up and the maze gets that space during play; set once per frame in
   GameFrame() before LayoutUpdate() runs. */
static int g_hideBannerNow = 0;

/* =====================================================================
   === 2. SMALL HELPERS + RANDOM NUMBERS
   ===================================================================== */

#define HEX(h) { (unsigned char)(((h) >> 16) & 255), (unsigned char)(((h) >> 8) & 255), (unsigned char)((h) & 255), 255 }

static Color Hx(unsigned h) { Color c = { (unsigned char)((h >> 16) & 255), (unsigned char)((h >> 8) & 255), (unsigned char)(h & 255), 255 }; return c; }
static Color Rgba(int r, int g, int b, int a) { Color c = { (unsigned char)r, (unsigned char)g, (unsigned char)b, (unsigned char)a }; return c; }
static float Clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
static int   Clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
static int   Mini(int a, int b) { return a < b ? a : b; }
static int   Maxi(int a, int b) { return a > b ? a : b; }
static float Lerpf(float a, float b, float t) { return a + (b - a) * t; }
static float Sq(float v) { return v * v; }
static float Minf(float a, float b) { return a < b ? a : b; }
static float Maxf(float a, float b) { return a > b ? a : b; }
static Color Mix(Color a, Color b, float t) {
    t = Clampf(t, 0, 1);
    return Rgba((int)Lerpf(a.r, b.r, t), (int)Lerpf(a.g, b.g, t), (int)Lerpf(a.b, b.b, t), (int)Lerpf(a.a, b.a, t));
}
static Color Alpha(Color c, float a) { return Fade(c, a); }
static Color Lighter(Color c, float t) { return Mix(c, Rgba(255, 255, 255, c.a), t); }
static Color Darker(Color c, float t) { return Mix(c, Rgba(0, 0, 0, c.a), t); }
static float EaseOutBack(float t) { t = Clampf(t, 0, 1); float c1 = 1.70158f, c3 = c1 + 1; return 1 + c3 * powf(t - 1, 3) + c1 * powf(t - 1, 2); }

/* Our own random generator: identical on every device, so the DAILY maze
   is the same for every player, and generation can be tested exactly.   */
typedef struct { uint64_t s; } Rng;
static void RngSeed(Rng *r, uint64_t seed) {
    r->s = seed * 0x9E3779B97F4A7C15ULL + 0x1234567ULL;
    if (r->s == 0) r->s = 88172645463325252ULL;
    for (int i = 0; i < 8; i++) { r->s ^= r->s >> 12; r->s ^= r->s << 25; r->s ^= r->s >> 27; }
}
static uint32_t RngNext(Rng *r) {
    uint64_t x = r->s; x ^= x >> 12; x ^= x << 25; x ^= x >> 27; r->s = x;
    return (uint32_t)((x * 0x2545F4914F6CDD1DULL) >> 32);
}
static int   RngInt(Rng *r, int n) { return n <= 1 ? 0 : (int)(RngNext(r) % (uint32_t)n); }
static float RngF(Rng *r) { return (RngNext(r) >> 8) * (1.0f / 16777216.0f); }
static int   RngRange(Rng *r, int lo, int hi) { return lo + RngInt(r, hi - lo + 1); }
static Rng   g_fx;    /* for visual randomness (particles) */
static float Rf(float lo, float hi) { return lo + (hi - lo) * RngF(&g_fx); }

static uint32_t Hash2(int a, int b) {
    uint32_t h = (uint32_t)a * 374761393u + (uint32_t)b * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u; return h ^ (h >> 16);
}

/* days since 1970-01-01 for a calendar date (used for the daily maze/streak) */
static int DaysFromCivil(int y, int m, int d) {
    y -= m <= 2; int era = (y >= 0 ? y : y - 399) / 400; int yoe = y - era * 400;
    int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1; int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}
static int TodayNumber(void) {
    time_t t = time(NULL); struct tm *lt = localtime(&t);
    if (!lt) return (int)(t / 86400);
    return DaysFromCivil(lt->tm_year + 1900, lt->tm_mon + 1, lt->tm_mday);
}

/* =====================================================================
   === 3. GAME DATA TABLES
   ===================================================================== */

/* ---- difficulties ---- */
enum { DIFF_EASY, DIFF_MEDIUM, DIFF_HARD, DIFF_INSANE, DIFF_COUNT };

typedef struct {
    const char *name;
    int w, h;              /* maze size in cells (Easy is 14x14, old game was 8x8) */
    float timeLimit;       /* seconds per attempt */
    int attempts;          /* attempts (tries) allowed */
    int keys, sw, tele, ice, spikes, oneways, movers, decoys, coins, clocks, checks;
    float braid;           /* share of dead ends turned into loops (more = more route choices) */
    float extra;           /* share of extra random openings */
    int rooms;             /* open rooms carved in */
    float newest;          /* 0..1: high = long winding corridors, low = many short branches */
    int fogRadius;         /* fog of war radius in cells (0 = fog off by default) */
    int baseXp, baseCoins;
} LevelSpec;

static const LevelSpec SPECS[DIFF_COUNT] = {
  /* name    w   h   time  try key sw tel ice spk ow mv dec coin clk chk braid extra rooms newest fog xp coin */
  {"EASY",   14, 14, 150,  5,  1,  0, 1,  6,  4, 1, 0, 0, 14, 2, 0, 0.18f, 0.006f, 2, 0.68f, 0,  40,  8},
  {"MEDIUM", 24, 24, 240,  4,  2,  1, 2,  10, 8, 3, 3, 1, 30, 3, 1, 0.15f, 0.004f, 3, 0.70f, 0,  90, 16},
  {"HARD",   40, 40, 420,  3,  3,  2, 3,  20, 16, 6, 6, 2, 60, 5, 2, 0.09f, 0.002f, 4, 0.80f, 6, 170, 32},
  {"INSANE", 56, 56, 640,  2,  3,  2, 3,  30, 26, 10, 10, 2, 90, 6, 3, 0.06f, 0.0012f, 4, 0.85f, 5, 300, 64},
};

/* ---- game modes ---- */
typedef enum { M_CLASSIC, M_DAILY, M_ENDLESS, M_PRACTICE } Mode;

/* ---- themes ---- */
enum { TH_FOREST, TH_DUNGEON, TH_SPACE, TH_TEMPLE, TH_CYBER, TH_ICE, TH_DESERT, TH_VOLCANO, TH_COUNT };
enum { AMB_LEAVES, AMB_DRIPS, AMB_STARS, AMB_DUST, AMB_SPARKS, AMB_SNOW, AMB_EMBERS, AMB_SAND };

typedef struct {
    const char *name;
    Color bgA, bgB;          /* background gradient */
    Color floorA, floorB;    /* checker floor */
    Color wall, wallHi;      /* wall body + top highlight */
    Color accent, glow;
    int amb;                 /* ambient particle kind */
    int scale, root; float bpm; int prog, perc, ambSnd;  /* music + ambience recipe */
    int surface;             /* footstep flavour */
    int price;
} Theme;

static const Theme THEMES[TH_COUNT] = {
  {"FOREST",  HEX(0x10281a), HEX(0x1f4a2e), HEX(0x5e9e57), HEX(0x67aa60), HEX(0x2b4726), HEX(0x5d8f42), HEX(0xffd75e), HEX(0xfff3a0), AMB_LEAVES, 0, 57, 96,  0, 0, 0, 0,   0},
  {"DUNGEON", HEX(0x14151f), HEX(0x252838), HEX(0x6b6f7d), HEX(0x747886), HEX(0x2a2d3a), HEX(0x555b73), HEX(0xff9f43), HEX(0xffd08a), AMB_DRIPS,  1, 50, 84,  1, 1, 1, 1,   0},
  {"SPACE",   HEX(0x05061a), HEX(0x1a1050), HEX(0x2f3470), HEX(0x363c7c), HEX(0x0d0f2e), HEX(0x6a5cff), HEX(0x7df9ff), HEX(0xb4a7ff), AMB_STARS,  4, 55, 100, 2, 2, 2, 2, 150},
  {"TEMPLE",  HEX(0x2b1a0e), HEX(0x5a3a1c), HEX(0xd8b878), HEX(0xe0c083), HEX(0x7a5230), HEX(0xb98a52), HEX(0x22d3b0), HEX(0xfff0b0), AMB_DUST,   2, 52, 92,  3, 3, 3, 0, 200},
  {"CYBER",   HEX(0x08030f), HEX(0x1a0b33), HEX(0x22254a), HEX(0x292d58), HEX(0x0a0a14), HEX(0xff2fd0), HEX(0x00f0ff), HEX(0xff2fd0), AMB_SPARKS, 3, 57, 112, 4, 4, 4, 3, 250},
  {"ICE",     HEX(0x0b2a4a), HEX(0x2e6a9e), HEX(0xcfe9f7), HEX(0xd9f0fb), HEX(0x4f79a8), HEX(0x9fc7ee), HEX(0x4de0ff), HEX(0xffffff), AMB_SNOW,   0, 59, 88,  5, 0, 5, 4, 250},
  {"DESERT",  HEX(0x3a1f0f), HEX(0xa15d2c), HEX(0xe5c088), HEX(0xecc994), HEX(0xa5602f), HEX(0xd18a4a), HEX(0xff6f3c), HEX(0xffe6a3), AMB_SAND,   5, 54, 90,  6, 3, 6, 4, 300},
  {"VOLCANO", HEX(0x1a0505), HEX(0x5c1408), HEX(0x5a4646), HEX(0x634d4d), HEX(0x1f1010), HEX(0xff5a1f), HEX(0xffb02e), HEX(0xff7a2e), AMB_EMBERS, 3, 47, 104, 7, 1, 7, 2, 350},
};

/* ---- player characters + colours (all drawn with shapes, no image files) ---- */
enum { CH_RUNNER, CH_ROBO, CH_GHOST, CH_KITTY, CH_KNIGHT, CH_ALIEN, CH_NINJA, CH_COUNT };
static const char *CHAR_NAMES[CH_COUNT] = { "RUNNER", "ROBO", "GHOSTY", "KITTY", "KNIGHT", "ALIEN", "NINJA" };
static const int CHAR_PRICE[CH_COUNT] = { 0, 150, 200, 250, 350, 450, 600 };
static const int CHAR_LEVEL[CH_COUNT] = { 1, 2, 3, 4, 6, 8, 10 };

enum { COL_SKY, COL_RUBY, COL_MINT, COL_SUN, COL_ROSE, COL_GRAPE, COL_AQUA, COL_RAINBOW, COL_COUNT };
static const char *COL_NAMES[COL_COUNT] = { "SKY", "RUBY", "MINT", "SUNNY", "ROSE", "GRAPE", "AQUA", "RAINBOW" };
static const unsigned COL_HEX[COL_COUNT] = { 0x2f8bff, 0xff4d5a, 0x2ee59d, 0xffc93c, 0xff7ac8, 0x9b6bff, 0x25d4e6, 0xffffff };
static const int COL_PRICE[COL_COUNT] = { 0, 60, 60, 100, 100, 150, 150, 400 };

/* ---- stats (drive the achievements) ---- */
enum { ST_WINS, ST_PLAYS, ST_COINS, ST_KEYS, ST_TRAPS, ST_ICE, ST_TELE, ST_HARD_WINS, ST_INSANE_WINS,
       ST_FAST_EASY, ST_3STAR_HARD, ST_ENDLESS_BEST, ST_STREAK_BEST, ST_LEVEL, ST_NOHINT, ST_LASTTRY,
       ST_FOG_WINS, ST_DECOY_WINS, ST_ITEMS, ST_DAILY_WINS, ST_COUNT };

typedef struct { const char *name, *desc; int stat, target, reward; } Achievement;
static const Achievement ACH[] = {
  {"First Escape",      "Win your first maze",                        ST_WINS,         1,   20},
  {"Getting Good",      "Win 10 mazes",                               ST_WINS,         10,  50},
  {"Maze Master",       "Win 50 mazes",                               ST_WINS,         50, 200},
  {"Penny Pincher",     "Collect 200 coins",                          ST_COINS,        200, 30},
  {"Treasure Hunter",   "Collect 2000 coins",                         ST_COINS,        2000, 150},
  {"Locksmith",         "Pick up 25 keys",                            ST_KEYS,         25,  60},
  {"Ouch!",             "Get hit by 15 spike traps",                  ST_TRAPS,        15,  30},
  {"Ice Skater",        "Slide over 100 ice tiles",                   ST_ICE,          100, 60},
  {"Wormhole Traveler", "Use teleporters 25 times",                   ST_TELE,         25,  60},
  {"Big Maze Energy",   "Win a HARD maze",                            ST_HARD_WINS,    1,  100},
  {"Insanity",          "Win an INSANE maze",                         ST_INSANE_WINS,  1,  250},
  {"Lightning Fast",    "Win an EASY maze in under 40 seconds",       ST_FAST_EASY,    1,   80},
  {"Perfectionist",     "Earn 3 stars on HARD or INSANE",             ST_3STAR_HARD,   1,  150},
  {"Daily Habit",       "Reach a 3-day daily streak",                 ST_STREAK_BEST,  3,   60},
  {"Weekly Warrior",    "Reach a 7-day daily streak",                 ST_STREAK_BEST,  7,  200},
  {"Endless Runner",    "Reach level 10 in Endless mode",             ST_ENDLESS_BEST, 10, 150},
  {"Sharp Eyes",        "Win 5 mazes that have fake exits",           ST_DECOY_WINS,   5,   80},
  {"No Help Needed",    "Win 10 MEDIUM+ mazes without a hint",        ST_NOHINT,       10, 100},
  {"Comeback Kid",      "Win on your very last attempt",              ST_LASTTRY,      1,   40},
  {"Fog Walker",        "Win a HARD+ maze with fog of war on",        ST_FOG_WINS,     1,  100},
  {"Rising Star",       "Reach player level 10",                      ST_LEVEL,        10, 100},
  {"Fashionista",       "Own 6 cosmetic items",                       ST_ITEMS,        6,   80},
};
#define ACH_COUNT ((int)(sizeof(ACH) / sizeof(ACH[0])))

/* =====================================================================
   === 4. SAVE FILE  (one small binary file, works on desktop + Android)
   ===================================================================== */

#define SAVE_FILE   "wallwalker.sav"
#define SAVE_MAGIC  0x574C4B32u
#define TOP_N       5

typedef struct { float time; int moves; int day; } Rec;

typedef struct {
    uint32_t magic;
    int coins, xp, level;
    int selChar, selColor, selTheme;          /* selTheme -1 = random */
    uint32_t ownChars, ownColors, ownThemes;  /* bit masks */
    uint32_t ach;                             /* achievement bits */
    int stat[ST_COUNT];
    Rec best[DIFF_COUNT][TOP_N]; int nbest[DIFF_COUNT];
    int bestMoves[DIFF_COUNT];
    int endlessBest;
    int dailyLast, dailyStreak, dailyBestStreak;
    float dailyBestTime;
    int noAds, packs;
    int musicVol, sfxVol;                     /* 0..10 */
    int haptics, ctrl, dpadSide, dpadSize, fogPref;
    int seenHelp;
    int gamesSinceAd;
    int spare[6];
} SaveData;

static SaveData g_save;

static void SaveDefaults(SaveData *s) {
    memset(s, 0, sizeof(*s));
    s->magic = SAVE_MAGIC; s->level = 1;
    s->selChar = CH_RUNNER; s->selColor = COL_SKY; s->selTheme = -1;
    s->ownChars = 1u << CH_RUNNER; s->ownColors = 1u << COL_SKY;
    s->ownThemes = (1u << TH_FOREST) | (1u << TH_DUNGEON);
    for (int d = 0; d < DIFF_COUNT; d++) s->bestMoves[d] = 0;
    s->musicVol = 6; s->sfxVol = 8; s->haptics = 1; s->ctrl = 0; s->dpadSide = 0; s->dpadSize = 1; s->fogPref = 0;
    s->coins = 50;     /* welcome gift: enough for a couple of hints */
    s->stat[ST_LEVEL] = 1;
}
static void SaveLoad(void) {
    SaveDefaults(&g_save);
    int n = 0; unsigned char *d = LoadFileData(SAVE_FILE, &n);
    if (d) {
        if (n == (int)sizeof(SaveData)) {
            SaveData tmp; memcpy(&tmp, d, sizeof(tmp));
            if (tmp.magic == SAVE_MAGIC) g_save = tmp;
        }
        UnloadFileData(d);
    }
}
static void SaveStore(void) { SaveFileData(SAVE_FILE, &g_save, (int)sizeof(SaveData)); }

static int XpNeeded(int level) { return 80 + 40 * level; }
static int OwnedCount(void) {
    int n = 0;
    for (int i = 0; i < CH_COUNT; i++) if (g_save.ownChars & (1u << i)) n++;
    for (int i = 0; i < COL_COUNT; i++) if (g_save.ownColors & (1u << i)) n++;
    for (int i = 0; i < TH_COUNT; i++) if (g_save.ownThemes & (1u << i)) n++;
    return n - 4;  /* the four free starters do not count */
}

/* =====================================================================
   === 5. MAZE DATA + MOVEMENT RULES
   ---------------------------------------------------------------------
   A maze is a grid of CELLS. Walls (and doors, gates, arrows...) live on
   the EDGES between two cells, which makes one-way passages, locked doors
   and moving walls easy. Every cell also has a floor type (normal / ice)
   and at most one object (coin, key, switch, teleporter, exit ...).
   ===================================================================== */

#define MAXD 56                          /* biggest maze side (INSANE = 56) */

enum { DIR_UP, DIR_DOWN, DIR_LEFT, DIR_RIGHT };
static const int DR[4]  = { -1, 1, 0, 0 };
static const int DC[4]  = { 0, 0, -1, 1 };
static const int OPP[4] = { DIR_DOWN, DIR_UP, DIR_RIGHT, DIR_LEFT };

/* what stands on the edge that leaves a cell in some direction */
enum { E_WALL, E_OPEN, E_DOOR /*needs key of colour arg*/, E_GATE_ON /*open while switch arg is ON*/,
       E_GATE_OFF /*open while switch arg is OFF*/, E_MOVER /*moving wall, arg = timing offset*/,
       E_ONEWAY /*can leave only this way*/, E_ONEWAY_BACK /*the blocked side of a one-way*/ };
enum { FL_NORMAL, FL_ICE };
enum { OB_NONE, OB_COIN, OB_CLOCK, OB_KEY, OB_SWITCH, OB_TELE, OB_SPIKE, OB_CHECK, OB_CLUE, OB_EXIT, OB_FAKE, OB_START };

typedef struct { uint8_t e[4], ea[4]; uint8_t floor, obj, arg; } Cell;

typedef struct {
    int w, h;
    Cell cell[MAXD][MAXD];
    int sr, sc, er, ec;                  /* start + the real exit */
    int nfake; short fr[4], fc[4];       /* decoy exits */
    int ntele; short tr[4][2], tc[4][2]; /* teleporter pairs */
    int nkeys, nsw;                      /* how many key colours / switch channels exist */
    int nclue; char clue[3][80];
    int ncheck, ncoins, par;             /* par = fewest moves that solve it */
} Maze;

static int InB(const Maze *m, int r, int c) { return r >= 0 && c >= 0 && r < m->h && c < m->w; }

static void SetEdge(Maze *m, int r, int c, int d, int type, int arg) {
    int nr = r + DR[d], nc = c + DC[d];
    m->cell[r][c].e[d] = (uint8_t)type; m->cell[r][c].ea[d] = (uint8_t)arg;
    if (InB(m, nr, nc)) { m->cell[nr][nc].e[OPP[d]] = (uint8_t)type; m->cell[nr][nc].ea[OPP[d]] = (uint8_t)arg; }
}
static void SetOneWay(Maze *m, int r, int c, int d) {   /* travel (r,c) -> neighbour only */
    int nr = r + DR[d], nc = c + DC[d];
    m->cell[r][c].e[d] = E_ONEWAY; m->cell[r][c].ea[d] = 0;
    m->cell[nr][nc].e[OPP[d]] = E_ONEWAY_BACK; m->cell[nr][nc].ea[OPP[d]] = 0;
}

/* Moving walls open and close on a timer. Both the game and the solver
   use this, so what the solver promises matches what you play.          */
static int MoverOpenAt(float t, int phase) {
    float period = 2.8f, x = fmodf(t + phase * 0.7f, period);
    return x < period * 0.55f;
}
static float MoverClosingSoon(float t, int phase) {   /* 0..1 warning blink just before it shuts */
    float period = 2.8f, x = fmodf(t + phase * 0.7f, period), openEnd = period * 0.55f;
    return (x < openEnd && openEnd - x < 0.45f) ? 1.0f : 0.0f;
}

/* ---- player state that matters for solving: where + keys held + switch states ---- */
typedef struct { short r, c; uint8_t keys, sw; } PS;

typedef struct {
    float time;                       /* game clock for moving walls; <0 = treat them as open (solver) */
    const uint8_t (*sealed)[MAXD];    /* fake exits already collapsed; NULL = fake exits block (solver) */
} MoveEnv;

typedef struct { int n; short r[72], c[72]; uint8_t jump[72]; } StepPath;

static int CanCross(const Maze *m, const PS *s, int r, int c, int d, const MoveEnv *env) {
    int nr = r + DR[d], nc = c + DC[d];
    if (!InB(m, nr, nc)) return 0;
    const Cell *cl = &m->cell[r][c];
    switch (cl->e[d]) {
        case E_OPEN: case E_ONEWAY: break;
        case E_DOOR:     if (!(s->keys & (1 << cl->ea[d]))) return 0; break;
        case E_GATE_ON:  if (!(s->sw & (1 << cl->ea[d]))) return 0; break;
        case E_GATE_OFF: if (s->sw & (1 << cl->ea[d])) return 0; break;
        case E_MOVER:    if (env->time >= 0 && !MoverOpenAt(env->time, cl->ea[d])) return 0; break;
        default: return 0;
    }
    if (m->cell[nr][nc].obj == OB_FAKE) { if (!env->sealed || env->sealed[nr][nc]) return 0; }
    return 1;
}

/* THE movement rule. One call = one player move (a step, or a whole ice slide,
   or a step that ends in a teleport). The game and the solver both call it. */
static int TryStep(const Maze *m, const PS *in, int d, const MoveEnv *env, PS *out, StepPath *sp) {
    PS s = *in; int n = 0;
    if (!CanCross(m, &s, s.r, s.c, d, env)) return 0;
    for (;;) {
        s.r = (short)(s.r + DR[d]); s.c = (short)(s.c + DC[d]);
        const Cell *cl = &m->cell[s.r][s.c];
        if (sp && n < 70) { sp->r[n] = s.r; sp->c[n] = s.c; sp->jump[n] = 0; n++; }
        if (cl->obj == OB_KEY) s.keys |= (uint8_t)(1 << cl->arg);
        if (cl->obj == OB_SWITCH) s.sw ^= (uint8_t)(1 << cl->arg);
        if (cl->obj == OB_TELE) {
            int p = cl->arg, side = (m->tr[p][0] == s.r && m->tc[p][0] == s.c) ? 1 : 0;
            s.r = m->tr[p][side]; s.c = m->tc[p][side];
            if (sp && n < 70) { sp->r[n] = s.r; sp->c[n] = s.c; sp->jump[n] = 1; n++; }
            break;
        }
        if (cl->obj == OB_EXIT || cl->obj == OB_FAKE) break;
        if (cl->floor != FL_ICE) break;                     /* only ice keeps you sliding */
        if (!CanCross(m, &s, s.r, s.c, d, env)) break;      /* hit a wall: stop */
    }
    if (sp) sp->n = n;
    *out = s; return 1;
}

/* =====================================================================
   === 6. SOLVER  (breadth-first search over every possible game state)
   ---------------------------------------------------------------------
   State = (cell, keys held, switch positions). The generator uses it to
   PROVE a maze is winnable AND that you can never get stuck (no
   soft-locks); the game uses it to draw the hint path.
   ===================================================================== */

#define NKS 32
#define MAXS (MAXD * MAXD * NKS)

static int32_t s_par[MAXS], s_queue[MAXS], s_q2[MAXS], s_succ[MAXS * 4], s_rs[MAXS + 2], s_rl[MAXS * 4];
static int16_t s_dist[MAXS];
static uint8_t s_pdir[MAXS], s_can[MAXS];
static int s_goal = -1, s_visited = 0;

static int SIdx(const Maze *m, PS s) { return ((s.r * m->w + s.c) << 5) | ((s.keys & 7) << 2) | (s.sw & 3); }
static PS SDec(const Maze *m, int idx) {
    PS p; int cell = idx >> 5; p.r = (short)(cell / m->w); p.c = (short)(cell % m->w);
    p.keys = (uint8_t)((idx >> 2) & 7); p.sw = (uint8_t)(idx & 3); return p;
}

typedef struct { int ok, par, softlock, visited; } SolveInfo;

/* full = also prove there are no soft-locks (every reachable state can still reach the exit) */
static SolveInfo SolveMaze(const Maze *m, PS start, int full) {
    SolveInfo info = { 0, 0, 0, 0 };
    MoveEnv env = { -1.0f, NULL };
    int nstates = m->w * m->h * NKS;
    for (int i = 0; i < nstates; i++) s_par[i] = -2;
    int qh = 0, qt = 0, first = SIdx(m, start);
    s_par[first] = -1; s_dist[first] = 0; s_queue[qt++] = first; s_goal = -1;
    while (qh < qt) {
        int cur = s_queue[qh++]; PS ps = SDec(m, cur);
        if (ps.r == m->er && ps.c == m->ec) {                     /* reached the exit: terminal */
            if (s_goal < 0) s_goal = cur;
            if (full) for (int d = 0; d < 4; d++) s_succ[cur * 4 + d] = -1;
            continue;
        }
        for (int d = 0; d < 4; d++) {
            PS nx; int to = -1;
            if (TryStep(m, &ps, d, &env, &nx, NULL)) {
                to = SIdx(m, nx);
                if (s_par[to] == -2) { s_par[to] = cur; s_pdir[to] = (uint8_t)d; s_dist[to] = (int16_t)(s_dist[cur] + 1); s_queue[qt++] = to; }
            }
            if (full) s_succ[cur * 4 + d] = to;
        }
    }
    s_visited = qt; info.visited = qt;
    if (s_goal < 0) return info;
    info.ok = 1; info.par = s_dist[s_goal];
    if (!full) return info;

    /* reverse graph -> which states can still reach the exit? */
    for (int i = 0; i <= nstates; i++) s_rs[i] = 0;
    for (int i = 0; i < qt; i++) { int u = s_queue[i]; for (int d = 0; d < 4; d++) { int v = s_succ[u * 4 + d]; if (v >= 0) s_rs[v + 1]++; } }
    for (int i = 0; i < nstates; i++) s_rs[i + 1] += s_rs[i];
    static int32_t fillp[MAXS];
    for (int i = 0; i < nstates; i++) fillp[i] = s_rs[i];
    for (int i = 0; i < qt; i++) { int u = s_queue[i]; for (int d = 0; d < 4; d++) { int v = s_succ[u * 4 + d]; if (v >= 0) s_rl[fillp[v]++] = u; } }
    for (int i = 0; i < qt; i++) s_can[s_queue[i]] = 0;
    int h2 = 0, t2 = 0;
    for (int i = 0; i < qt; i++) { int u = s_queue[i]; PS p = SDec(m, u); if (p.r == m->er && p.c == m->ec) { s_can[u] = 1; s_q2[t2++] = u; } }
    while (h2 < t2) {
        int v = s_q2[h2++];
        for (int k = s_rs[v]; k < s_rs[v + 1]; k++) { int u = s_rl[k]; if (!s_can[u]) { s_can[u] = 1; s_q2[t2++] = u; } }
    }
    for (int i = 0; i < qt; i++) if (!s_can[s_queue[i]]) { info.softlock = 1; info.ok = 0; break; }
    return info;
}

typedef struct { int n; short r[1024], c[1024]; uint8_t dir[1024]; } HintPath;

/* Shortest route from the player's CURRENT state to the exit (for the hint button). */
static int SolveHint(const Maze *m, PS from, HintPath *hp) {
    SolveInfo si = SolveMaze(m, from, 0);
    hp->n = 0;
    if (!si.ok) return 0;
    int chain[1024], n = 0;
    for (int cur = s_goal; cur >= 0 && n < 1024; cur = s_par[cur]) chain[n++] = cur;
    for (int i = n - 1; i >= 0; i--) {
        PS p = SDec(m, chain[i]); int k = hp->n++;
        hp->r[k] = p.r; hp->c[k] = p.c; hp->dir[k] = (i == n - 1) ? 0 : s_pdir[chain[i]];
    }
    return 1;
}

/* =====================================================================
   === 7. MAZE GENERATOR
   ---------------------------------------------------------------------
   Step 1  carve a "perfect" maze (growing-tree algorithm)
   Step 2  add loops, extra openings and open rooms -> MANY routes,
           plus dead ends that waste your time
   Step 3  pick start, the real exit and decoy exits
   Step 4  add mechanics one by one (doors+keys, switches+gates, moving
           walls, one-way arrows, teleporters, ice, spikes, checkpoints,
           coins, clocks, clues). After each risky one the SOLVER checks
           the maze is still winnable with no soft-lock; if not, that
           piece is thrown away.
   ===================================================================== */

typedef struct { int n; short r[MAXD * MAXD], c[MAXD * MAXD]; } Path;
static Path g_path;
static int g_bd[MAXD][MAXD], g_bp[MAXD][MAXD];     /* main BFS: distance + parent */
static int g_td[MAXD][MAXD], g_tp[MAXD][MAXD];     /* scratch BFS for tests */
static Maze g_snap, g_best;

/* structural BFS: any non-wall edge counts as passable (doors, gates, arrows too).
   Optionally pretend one edge (br,bc,bd) does not exist. */
static int Bfs(const Maze *m, int sr, int sc, int br, int bc, int bd, int (*dist)[MAXD], int (*prev)[MAXD]) {
    static short qr[MAXD * MAXD], qc[MAXD * MAXD];
    for (int r = 0; r < m->h; r++) for (int c = 0; c < m->w; c++) { dist[r][c] = -1; prev[r][c] = -1; }
    int h = 0, t = 0; qr[t] = (short)sr; qc[t] = (short)sc; t++; dist[sr][sc] = 0;
    while (h < t) {
        int r = qr[h], c = qc[h]; h++;
        for (int d = 0; d < 4; d++) {
            if (m->cell[r][c].e[d] == E_WALL) continue;
            int nr = r + DR[d], nc = c + DC[d];
            if (!InB(m, nr, nc) || dist[nr][nc] >= 0) continue;
            if (br >= 0 && ((r == br && c == bc && d == bd) || (nr == br && nc == bc && OPP[d] == bd))) continue;
            dist[nr][nc] = dist[r][c] + 1; prev[nr][nc] = r * MAXD + c;
            qr[t] = (short)nr; qc[t] = (short)nc; t++;
        }
    }
    return t;
}

static void SolPath(const Maze *m, Path *p) {            /* start -> exit along a shortest structural route */
    Bfs(m, m->sr, m->sc, -1, 0, 0, g_bd, g_bp);
    p->n = 0;
    if (g_bd[m->er][m->ec] < 0) return;
    int n = g_bd[m->er][m->ec] + 1, r = m->er, c = m->ec;
    for (int i = n - 1; i >= 0; i--) {
        p->r[i] = (short)r; p->c[i] = (short)c;
        int pv = g_bp[r][c]; if (pv < 0) break; r = pv / MAXD; c = pv % MAXD;
    }
    p->n = n;
}
static uint8_t g_isBr[MAXD][MAXD][4];      /* 1 = this edge lies on no loop (removing it splits the maze) */
static void ComputeBridges(const Maze *m) {   /* Tarjan bridge search, iterative */
    static int disc[MAXD][MAXD], low[MAXD][MAXD];
    static short sr_[MAXD * MAXD], sc_[MAXD * MAXD]; static int8_t spd[MAXD * MAXD], snd[MAXD * MAXD];
    memset(g_isBr, 0, sizeof(g_isBr));
    for (int r = 0; r < m->h; r++) for (int c = 0; c < m->w; c++) disc[r][c] = -1;
    int sp = 0, timer = 0;
    sr_[0] = (short)m->sr; sc_[0] = (short)m->sc; spd[0] = -1; snd[0] = 0; sp = 1;
    disc[m->sr][m->sc] = low[m->sr][m->sc] = timer++;
    while (sp > 0) {
        int r = sr_[sp - 1], c = sc_[sp - 1], pd = spd[sp - 1];
        if (snd[sp - 1] < 4) {
            int d = snd[sp - 1]++;
            if (m->cell[r][c].e[d] == E_WALL) continue;
            int nr = r + DR[d], nc = c + DC[d];
            if (!InB(m, nr, nc)) continue;
            if (pd >= 0 && d == OPP[pd]) continue;                 /* the edge we came along */
            if (disc[nr][nc] >= 0) { if (disc[nr][nc] < low[r][c]) low[r][c] = disc[nr][nc]; continue; }
            disc[nr][nc] = low[nr][nc] = timer++;
            sr_[sp] = (short)nr; sc_[sp] = (short)nc; spd[sp] = (int8_t)d; snd[sp] = 0; sp++;
        } else {
            sp--;
            if (sp > 0) {
                int pr = sr_[sp - 1], pc = sc_[sp - 1];
                if (low[r][c] < low[pr][pc]) low[pr][pc] = low[r][c];
                if (low[r][c] > disc[pr][pc]) { g_isBr[pr][pc][pd] = 1; g_isBr[r][c][OPP[pd]] = 1; }
            }
        }
    }
}
static int IsBridge(const Maze *m, int r, int c, int d) { (void)m; return g_isBr[r][c][d]; }
static int Deg(const Maze *m, int r, int c) {
    int n = 0; for (int d = 0; d < 4; d++) if (m->cell[r][c].e[d] != E_WALL && InB(m, r + DR[d], c + DC[d])) n++;
    return n;
}
static int FreeCell(const Maze *m, int r, int c) { const Cell *x = &m->cell[r][c]; return x->obj == OB_NONE && x->floor == FL_NORMAL; }
static int Valid(const Maze *m) {
    PS s = { (short)m->sr, (short)m->sc, 0, 0 };
    return SolveMaze(m, s, 1).ok;
}

/* ---------- step 1 + 2: the maze itself ---------- */
static void CarveBase(Maze *m, const LevelSpec *sp, Rng *rg) {
    memset(m, 0, sizeof(*m)); m->w = sp->w; m->h = sp->h;
    static uint8_t vis[MAXD][MAXD]; static short act[MAXD * MAXD];
    memset(vis, 0, sizeof(vis));
    int na = 0, s0 = RngInt(rg, m->w * m->h);
    vis[s0 / m->w][s0 % m->w] = 1; act[na++] = (short)s0;
    while (na > 0) {
        int i = (RngF(rg) < sp->newest) ? na - 1 : RngInt(rg, na);
        int r = act[i] / m->w, c = act[i] % m->w, nb[4], k = 0;
        for (int d = 0; d < 4; d++) { int nr = r + DR[d], nc = c + DC[d]; if (InB(m, nr, nc) && !vis[nr][nc]) nb[k++] = d; }
        if (k == 0) { act[i] = act[--na]; continue; }
        int d = nb[RngInt(rg, k)], nr = r + DR[d], nc = c + DC[d];
        SetEdge(m, r, c, d, E_OPEN, 0); vis[nr][nc] = 1; act[na++] = (short)(nr * m->w + nc);
    }
}
static void AddLoops(Maze *m, const LevelSpec *sp, Rng *rg) {
    for (int r = 0; r < m->h; r++) for (int c = 0; c < m->w; c++) {          /* dead ends -> loops */
        if (Deg(m, r, c) != 1 || RngF(rg) >= sp->braid) continue;
        int cand[4], k = 0;
        for (int d = 0; d < 4; d++) if (m->cell[r][c].e[d] == E_WALL && InB(m, r + DR[d], c + DC[d])) cand[k++] = d;
        if (k) SetEdge(m, r, c, cand[RngInt(rg, k)], E_OPEN, 0);
    }
    for (int r = 0; r < m->h; r++) for (int c = 0; c < m->w; c++)            /* random extra openings */
        for (int d = 1; d < 4; d += 2) {                                      /* DOWN and RIGHT */
            int dd = (d == 1) ? DIR_DOWN : DIR_RIGHT;
            if (InB(m, r + DR[dd], c + DC[dd]) && m->cell[r][c].e[dd] == E_WALL && RngF(rg) < sp->extra) SetEdge(m, r, c, dd, E_OPEN, 0);
        }
    for (int i = 0; i < sp->rooms; i++) {                                     /* open rooms (a few pillars stay) */
        int rw = RngRange(rg, 2, m->w >= 24 ? 4 : 3), rh = RngRange(rg, 2, m->h >= 24 ? 4 : 3);
        int r0 = RngInt(rg, m->h - rh + 1), c0 = RngInt(rg, m->w - rw + 1);
        for (int r = r0; r < r0 + rh; r++) for (int c = c0; c < c0 + rw; c++) {
            if (c + 1 < c0 + rw && RngF(rg) < 0.86f) SetEdge(m, r, c, DIR_RIGHT, E_OPEN, 0);
            if (r + 1 < r0 + rh && RngF(rg) < 0.86f) SetEdge(m, r, c, DIR_DOWN, E_OPEN, 0);
        }
    }
}

/* ---------- step 3: start, real exit, decoy exits ---------- */
static int PlaceEnds(Maze *m, const LevelSpec *sp, Rng *rg) {
    int W = m->w, H = m->h, corner = RngInt(rg, 4);
    int sr = (corner & 1) ? H - 1 - RngInt(rg, 3) : RngInt(rg, 3);
    int sc = (corner & 2) ? W - 1 - RngInt(rg, 3) : RngInt(rg, 3);
    Bfs(m, sr, sc, -1, 0, 0, g_bd, g_bp);
    int maxd = 0;
    for (int r = 0; r < H; r++) for (int c = 0; c < W; c++) if (g_bd[r][c] > maxd) maxd = g_bd[r][c];
    static short cr[MAXD * MAXD], cc[MAXD * MAXD]; int nc = 0;
    float thr[3] = { 0.80f, 0.65f, 0.45f };
    for (int t = 0; t < 3 && nc < 4; t++) {
        nc = 0;
        for (int r = 0; r < H; r++) for (int c = 0; c < W; c++) if (g_bd[r][c] >= thr[t] * maxd && !(r == sr && c == sc)) { cr[nc] = (short)r; cc[nc] = (short)c; nc++; }
    }
    if (nc == 0) return 0;
    int pick = RngInt(rg, nc);
    if (RngF(rg) < 0.75f) for (int t = 0; t < 40; t++) { int q = RngInt(rg, nc); if (Deg(m, cr[q], cc[q]) == 1) { pick = q; break; } }
    m->sr = sr; m->sc = sc; m->er = cr[pick]; m->ec = cc[pick];
    m->cell[m->sr][m->sc].obj = OB_START; m->cell[m->er][m->ec].obj = OB_EXIT;

    static uint8_t onp[MAXD][MAXD]; memset(onp, 0, sizeof(onp));
    for (int r = m->er, c = m->ec; ;) { onp[r][c] = 1; int pv = g_bp[r][c]; if (pv < 0) break; r = pv / MAXD; c = pv % MAXD; }
    m->nfake = 0;
    for (int tries = 0; tries < 600 && m->nfake < sp->decoys && m->nfake < 4; tries++) {
        int r = RngInt(rg, H), c = RngInt(rg, W);
        if (m->cell[r][c].obj != OB_NONE || onp[r][c] || g_bd[r][c] < 0.40f * maxd) continue;
        if (tries < 400 && Deg(m, r, c) != 1) continue;
        if (Deg(m, r, c) > 2) continue;
        int far = (W + H) / 5, ok = abs(r - m->er) + abs(c - m->ec) >= far;
        for (int i = 0; i < m->nfake && ok; i++) if (abs(r - m->fr[i]) + abs(c - m->fc[i]) < (W + H) / 6) ok = 0;
        if (!ok) continue;
        m->cell[r][c].obj = OB_FAKE; m->fr[m->nfake] = (short)r; m->fc[m->nfake] = (short)c; m->nfake++;
    }
    return g_bd[m->er][m->ec] > 0 ? g_bd[m->er][m->ec] : 0;
}

/* ---------- step 4: mechanics ---------- */

/* pick a cell for a key/switch inside the region dist[][] in 0..maxDist (the START side of a barrier),
   off the main route, preferring dead ends and places far from the start */
static int PickInRegion(Maze *m, Rng *rg, int (*dist)[MAXD], int maxDist, int *outR, int *outC) {
    static uint8_t onp[MAXD][MAXD]; memset(onp, 0, sizeof(onp));
    for (int i = 0; i < g_path.n; i++) onp[g_path.r[i]][g_path.c[i]] = 1;
    int maxd = 0;
    for (int r = 0; r < m->h; r++) for (int c = 0; c < m->w; c++) if (dist[r][c] >= 0 && dist[r][c] <= maxDist && dist[r][c] > maxd) maxd = dist[r][c];
    static short dr_[MAXD * MAXD], dc_[MAXD * MAXD], or_[MAXD * MAXD], oc_[MAXD * MAXD]; int nd = 0, no = 0;
    for (int r = 0; r < m->h; r++) for (int c = 0; c < m->w; c++) {
        if (dist[r][c] < 0 || dist[r][c] > maxDist || !FreeCell(m, r, c) || dist[r][c] < 0.25f * maxd || onp[r][c]) continue;
        if (Deg(m, r, c) == 1) { dr_[nd] = (short)r; dc_[nd] = (short)c; nd++; } else { or_[no] = (short)r; oc_[no] = (short)c; no++; }
    }
    if (nd && (RngF(rg) < 0.85f || !no)) { int q = RngInt(rg, nd); *outR = dr_[q]; *outC = dc_[q]; return 1; }
    if (no) { int q = RngInt(rg, no); *outR = or_[q]; *outC = oc_[q]; return 1; }
    return 0;
}

/* find an open edge on the main route that is a bridge, near path fraction `frac` */
static int FindBridgeNear(Maze *m, Rng *rg, float frac, int *outR, int *outC, int *outD) {
    SolPath(m, &g_path);
    int L = g_path.n; if (L < 12) return 0;
    int center = (int)(frac * (L - 1)) + RngRange(rg, -L / 14, L / 14);
    for (int off = 0; off < L / 4; off++)
        for (int sgn = -1; sgn <= 1; sgn += 2) {
            int i = center + sgn * off; if (i < 3 || i >= L - 3) continue;
            int r = g_path.r[i], c = g_path.c[i], nr = g_path.r[i + 1], nc = g_path.c[i + 1], d = -1;
            for (int k = 0; k < 4; k++) if (r + DR[k] == nr && c + DC[k] == nc) d = k;
            if (d < 0 || m->cell[r][c].e[d] != E_OPEN) continue;
            if (!IsBridge(m, r, c, d)) continue;
            *outR = r; *outC = c; *outD = d; return 1;
        }
    return 0;
}

/* A barrier splits the maze into a START side and an EXIT side. Either ONE bridge edge on the
   main route becomes a door/gate, or a whole "line" of up to 5 edges around the start region does
   (that keeps loops intact). The matching key/switch goes on the start side. */
static int PlaceBarrier(Maze *m, Rng *rg, int etype, int arg, int obj, float frac) {
    SolPath(m, &g_path);
    int base = g_bd[m->er][m->ec]; if (base < 10) return 0;
    int mode = RngInt(rg, 2);
    for (int pass = 0; pass < 2; pass++) {
        if ((mode + pass) % 2 == 0) {
            int r, c, d, kr, kc;
            if (!FindBridgeNear(m, rg, frac, &r, &c, &d)) continue;
            Bfs(m, m->sr, m->sc, r, c, d, g_td, g_tp);
            if (!PickInRegion(m, rg, g_td, 1 << 30, &kr, &kc)) continue;
            SetEdge(m, r, c, d, etype, arg);
            m->cell[kr][kc].obj = (uint8_t)obj; m->cell[kr][kc].arg = (uint8_t)arg;
            return 1;
        } else {
            SolPath(m, &g_path);
            int t0 = (int)(frac * base), lo = Maxi(3, t0 - base / 6), hi = Mini(base - 3, t0 + base / 6), bestT = -1, bestN = 99, ties = 0;
            for (int t = lo; t <= hi; t++) {
                int n = 0, bad = 0;
                for (int r = 0; r < m->h && !bad; r++) for (int c = 0; c < m->w; c++) {
                    if (g_bd[r][c] < 0 || g_bd[r][c] > t) continue;
                    for (int d = 0; d < 4; d++) {
                        int nr = r + DR[d], nc = c + DC[d];
                        if (!InB(m, nr, nc) || g_bd[nr][nc] <= t || m->cell[r][c].e[d] == E_WALL) continue;
                        if (m->cell[r][c].e[d] != E_OPEN) bad = 1; else n++;
                    }
                }
                if (bad || n < 1 || n > 5) continue;
                if (n < bestN) { bestN = n; bestT = t; ties = 0; } else if (n == bestN && RngInt(rg, ++ties + 1) == 0) bestT = t;
            }
            if (bestT < 0) continue;
            int kr, kc; if (!PickInRegion(m, rg, g_bd, bestT, &kr, &kc)) continue;
            for (int r = 0; r < m->h; r++) for (int c = 0; c < m->w; c++) {
                if (g_bd[r][c] < 0 || g_bd[r][c] > bestT) continue;
                for (int d = 0; d < 4; d++) {
                    int nr = r + DR[d], nc = c + DC[d];
                    if (InB(m, nr, nc) && g_bd[nr][nc] > bestT && m->cell[r][c].e[d] == E_OPEN) SetEdge(m, r, c, d, etype, arg);
                }
            }
            m->cell[kr][kc].obj = (uint8_t)obj; m->cell[kr][kc].arg = (uint8_t)arg;
            return 1;
        }
    }
    return 0;
}
/* gates that are open at the start and SLAM SHUT when you press that switch (loop edges only) */
static int PlaceGateOff(Maze *m, Rng *rg, int ch) {
    for (int t = 0; t < 80; t++) {
        int r = RngInt(rg, m->h), c = RngInt(rg, m->w), d = RngInt(rg, 4);
        if (!InB(m, r + DR[d], c + DC[d]) || m->cell[r][c].e[d] != E_OPEN) continue;
        if (abs(r - m->sr) + abs(c - m->sc) < 4) continue;
        if (IsBridge(m, r, c, d)) continue;
        SetEdge(m, r, c, d, E_GATE_OFF, ch); return 1;
    }
    return 0;
}
static void PlaceMovers(Maze *m, Rng *rg, int n) {
    SolPath(m, &g_path);
    for (int placed = 0, t = 0; placed < n && t < 300; t++) {
        int r, c, d;
        if ((t & 1) && g_path.n > 12) {
            int i = RngRange(rg, g_path.n / 8, g_path.n - 3); r = g_path.r[i]; c = g_path.c[i];
            int nr = g_path.r[i + 1], nc = g_path.c[i + 1]; d = -1;
            for (int k = 0; k < 4; k++) if (r + DR[k] == nr && c + DC[k] == nc) d = k;
            if (d < 0) continue;
        } else { r = RngInt(rg, m->h); c = RngInt(rg, m->w); d = RngInt(rg, 4); }
        if (!InB(m, r + DR[d], c + DC[d]) || m->cell[r][c].e[d] != E_OPEN) continue;
        if (abs(r - m->sr) + abs(c - m->sc) < 3) continue;
        SetEdge(m, r, c, d, E_MOVER, RngInt(rg, 4)); placed++;
    }
}
static int PlaceOneWay(Maze *m, Rng *rg) {
    SolPath(m, &g_path);
    for (int t = 0; t < 60; t++) {
        int r, c, d;
        if (RngF(rg) < 0.4f && g_path.n > 8) {               /* along the route, pointing to the exit */
            int i = RngRange(rg, 2, g_path.n - 3); r = g_path.r[i]; c = g_path.c[i];
            int nr = g_path.r[i + 1], nc = g_path.c[i + 1]; d = -1;
            for (int k = 0; k < 4; k++) if (r + DR[k] == nr && c + DC[k] == nc) d = k;
            if (d < 0) continue;
        } else {                                              /* on a loop, random direction */
            r = RngInt(rg, m->h); c = RngInt(rg, m->w); d = RngInt(rg, 4);
            if (!InB(m, r + DR[d], c + DC[d]) || m->cell[r][c].e[d] != E_OPEN) continue;
            if (IsBridge(m, r, c, d)) continue;
        }
        if (m->cell[r][c].e[d] != E_OPEN) continue;
        if (abs(r - m->sr) + abs(c - m->sc) < 2) continue;
        SetOneWay(m, r, c, d); return 1;
    }
    return 0;
}
static int PlaceTele(Maze *m, Rng *rg, int p) {
    int W = m->w, H = m->h;
    for (int t = 0; t < 400; t++) {
        int r1 = RngInt(rg, H), c1 = RngInt(rg, W), r2 = RngInt(rg, H), c2 = RngInt(rg, W);
        if (!FreeCell(m, r1, c1) || !FreeCell(m, r2, c2) || Deg(m, r1, c1) > 2 || Deg(m, r2, c2) > 2) continue;
        if (abs(r1 - r2) + abs(c1 - c2) < (int)(0.35f * (W + H))) continue;
        if (abs(r1 - m->sr) + abs(c1 - m->sc) < 3 || abs(r2 - m->sr) + abs(c2 - m->sc) < 3) continue;
        m->cell[r1][c1].obj = OB_TELE; m->cell[r1][c1].arg = (uint8_t)p;
        m->cell[r2][c2].obj = OB_TELE; m->cell[r2][c2].arg = (uint8_t)p;
        m->tr[p][0] = (short)r1; m->tc[p][0] = (short)c1; m->tr[p][1] = (short)r2; m->tc[p][1] = (short)c2;
        return 1;
    }
    return 0;
}
static int PlaceIcePatch(Maze *m, Rng *rg, int size) {
    for (int t = 0; t < 80; t++) {
        int r = RngInt(rg, m->h), c = RngInt(rg, m->w);
        if (!FreeCell(m, r, c)) continue;
        int pr[8], pc[8], n = 0; pr[n] = r; pc[n] = c; n++;
        m->cell[r][c].floor = FL_ICE;
        for (int g = 0; g < 30 && n < size; g++) {
            int b = RngInt(rg, n), d = RngInt(rg, 4), nr = pr[b] + DR[d], nc = pc[b] + DC[d];
            if (!InB(m, nr, nc) || m->cell[pr[b]][pc[b]].e[d] != E_OPEN || !FreeCell(m, nr, nc)) continue;
            m->cell[nr][nc].floor = FL_ICE; pr[n] = nr; pc[n] = nc; n++;
        }
        return n;
    }
    return 0;
}
static void PlaceSpikes(Maze *m, Rng *rg, int n) {
    SolPath(m, &g_path);
    int onPathMax = n * 45 / 100, onPath = 0;
    static uint8_t onp[MAXD][MAXD]; memset(onp, 0, sizeof(onp));
    for (int i = 0; i < g_path.n; i++) onp[g_path.r[i]][g_path.c[i]] = 1;
    for (int placed = 0, t = 0; placed < n && t < 800; t++) {
        int r = RngInt(rg, m->h), c = RngInt(rg, m->w);
        if (!FreeCell(m, r, c) || abs(r - m->sr) + abs(c - m->sc) < 4) continue;
        if (onp[r][c]) { if (onPath >= onPathMax) continue; onPath++; }
        m->cell[r][c].obj = OB_SPIKE; placed++;
    }
}
static void PlaceChecks(Maze *m, int n) {
    SolPath(m, &g_path); m->ncheck = 0;
    for (int k = 1; k <= n; k++) {
        int i0 = (int)((float)k / (n + 1) * (g_path.n - 1));
        for (int off = 0; off < 8; off++) for (int s = -1; s <= 1; s += 2) {
            int i = i0 + s * off; if (i < 2 || i >= g_path.n - 2) continue;
            int r = g_path.r[i], c = g_path.c[i];
            if (!FreeCell(m, r, c)) continue;
            m->cell[r][c].obj = OB_CHECK; m->ncheck++; off = 99; break;
        }
    }
}
static void PlaceItems(Maze *m, Rng *rg, int obj, int n) {
    for (int placed = 0, t = 0; placed < n && t < 2000; t++) {
        int r = RngInt(rg, m->h), c = RngInt(rg, m->w); Cell *x = &m->cell[r][c];
        if (x->obj != OB_NONE) continue;
        if (obj != OB_COIN && x->floor == FL_ICE) continue;
        if (obj == OB_CLOCK && abs(r - m->sr) + abs(c - m->sc) < (m->w + m->h) / 5) continue;
        if (t < 800 && obj == OB_COIN && Deg(m, r, c) != 1 && RngF(rg) < 0.5f) continue;   /* coins like dead ends */
        x->obj = (uint8_t)obj; placed++;
        if (obj == OB_COIN) m->ncoins++;
    }
}

/* clues: tiny logic puzzle that reveals which exit is real */
static const char *CLUE_TEXT[7] = {
    "The real exit is in the TOP half of the maze.", "The real exit is in the BOTTOM half of the maze.",
    "The real exit is in the LEFT half of the maze.", "The real exit is in the RIGHT half of the maze.",
    "The real exit is the one CLOSEST to the start.", "The real exit is the one FARTHEST from the start.",
    "The real exit is the one nearest the CENTER." };
static int ClueTrue(const Maze *m, int pred, int er, int ec, const int *cr, const int *cc, int n) {
    float mr = (m->h - 1) / 2.0f, mc = (m->w - 1) / 2.0f;
    switch (pred) {
        case 0: return er < mr;  case 1: return er > mr;  case 2: return ec < mc;  case 3: return ec > mc;
        default: break;
    }
    float me = 1e9f, mx = -1e9f;
    for (int i = 0; i < n; i++) {
        float ds = (float)(Sq((float)(cr[i] - m->sr)) + Sq((float)(cc[i] - m->sc)));
        float dc = (float)(Sq(cr[i] - mr) + Sq(cc[i] - mc));
        float v = (pred == 6) ? dc : ds;
        if (v < me) me = v; if (v > mx) mx = v;
    }
    float mine = (pred == 6) ? (float)(Sq(er - mr) + Sq(ec - mc)) : (float)(Sq((float)(er - m->sr)) + Sq((float)(ec - m->sc)));
    if (pred == 5) return mine >= mx - 1e-3f;
    return mine <= me + 1e-3f;      /* 4: closest to start, 6: nearest centre */
}
static void MakeClues(Maze *m, Rng *rg) {
    m->nclue = 0;
    if (m->nfake == 0) return;
    int n = 1 + m->nfake, cr[5], cc[5], alive[5];
    cr[0] = m->er; cc[0] = m->ec;
    for (int i = 0; i < m->nfake; i++) { cr[i + 1] = m->fr[i]; cc[i + 1] = m->fc[i]; }
    for (int i = 0; i < n; i++) alive[i] = 1;
    for (int k = 0; k < 3; k++) {
        int best = -1, bestKill = 0, tie = 0;
        for (int p = 0; p < 7; p++) {
            if (!ClueTrue(m, p, cr[0], cc[0], cr, cc, n)) continue;
            int kill = 0; for (int i = 1; i < n; i++) if (alive[i] && !ClueTrue(m, p, cr[i], cc[i], cr, cc, n)) kill++;
            if (kill > bestKill || (kill == bestKill && kill > 0 && RngInt(rg, ++tie + 1) == 0)) { if (kill > bestKill) tie = 0; bestKill = kill; best = p; }
        }
        if (best < 0) break;
        for (int i = 1; i < n; i++) if (alive[i] && !ClueTrue(m, best, cr[i], cc[i], cr, cc, n)) alive[i] = 0;
        snprintf(m->clue[m->nclue++], 80, "%s", CLUE_TEXT[best]);
        int left = 0; for (int i = 1; i < n; i++) left += alive[i];
        if (left == 0) break;
    }
    Bfs(m, m->sr, m->sc, -1, 0, 0, g_bd, g_bp);
    int maxd = 0; for (int r = 0; r < m->h; r++) for (int c = 0; c < m->w; c++) if (g_bd[r][c] > maxd) maxd = g_bd[r][c];
    for (int i = 0; i < m->nclue; i++)
        for (int t = 0; t < 2000; t++) {
            int r = RngInt(rg, m->h), c = RngInt(rg, m->w);
            if (!FreeCell(m, r, c) || g_bd[r][c] < 0.2f * maxd || g_bd[r][c] > 0.85f * maxd) continue;
            if (t < 1200 && Deg(m, r, c) != 1) continue;
            m->cell[r][c].obj = OB_CLUE; m->cell[r][c].arg = (uint8_t)i; break;
        }
}

static void Mechanics(Maze *m, const LevelSpec *sp, Rng *rg) {
    /* doors + keys, one colour at a time, each proven by the solver */
    int nk = 0;
    for (int tries = 0; nk < sp->keys && tries < sp->keys * 4; tries++) {
        g_snap = *m;
        if (PlaceBarrier(m, rg, E_DOOR, nk, OB_KEY, (nk + 1.0f) / (sp->keys + 1.0f)) && Valid(m)) nk++; else *m = g_snap;
    }
    m->nkeys = nk;
    /* switches + gates */
    int ns = 0;
    for (int tries = 0; ns < sp->sw && tries < sp->sw * 4; tries++) {
        g_snap = *m;
        if (PlaceBarrier(m, rg, E_GATE_ON, ns, OB_SWITCH, (ns + 1.0f) / (sp->sw + 1.0f) * 0.9f + 0.03f) && Valid(m)) {
            ns++;
            int extra = 1 + m->w / 16;
            for (int g = 0; g < extra; g++) { g_snap = *m; if (!PlaceGateOff(m, rg, ns - 1) || !Valid(m)) { *m = g_snap; } }
        } else *m = g_snap;
    }
    m->nsw = ns;
    PlaceMovers(m, rg, sp->movers);
    for (int i = 0, tries = 0; i < sp->oneways && tries < sp->oneways * 4; tries++) { g_snap = *m; if (PlaceOneWay(m, rg) && Valid(m)) i++; else *m = g_snap; }
    m->ntele = 0;
    for (int p = 0; p < sp->tele; p++) { g_snap = *m; if (PlaceTele(m, rg, m->ntele) && Valid(m)) m->ntele++; else *m = g_snap; }
    /* ice: put down patches, then prove; if that fails retry with fewer (half, quarter, none) */
    g_snap = *m;
    for (int shift = 0; shift < 3; shift++) {
        int want = sp->ice >> shift;
        for (int placed = 0, t = 0; placed < want && t < 40; t++) placed += PlaceIcePatch(m, rg, RngRange(rg, 3, sp->w >= 24 ? 7 : 4));
        if (Valid(m)) break;
        *m = g_snap;
    }
    PlaceSpikes(m, rg, sp->spikes);
    PlaceChecks(m, sp->checks);
    m->ncoins = 0;
    PlaceItems(m, rg, OB_COIN, sp->coins);
    PlaceItems(m, rg, OB_CLOCK, sp->clocks);
    MakeClues(m, rg);
}

/* Build one complete level. Returns 1 if it met every quality target. */
static int GenerateLevel(Maze *m, const LevelSpec *sp, uint64_t seed) {
    int minPar = (int)((sp->w + sp->h) * 1.1f), maxPar = (int)(sp->timeLimit * 0.62f);
    int bestScore = 1 << 30, haveBest = 0;
    for (int attempt = 0; attempt < 14; attempt++) {
        Rng rg; RngSeed(&rg, seed * 2654435761ULL + (uint64_t)attempt * 7919ULL + 17);
        CarveBase(m, sp, &rg); AddLoops(m, sp, &rg);
        int base = PlaceEnds(m, sp, &rg);
        if (base < (int)((sp->w + sp->h) * 0.9f)) continue;
        ComputeBridges(m);
        Mechanics(m, sp, &rg);
        PS s = { (short)m->sr, (short)m->sc, 0, 0 };
        SolveInfo si = SolveMaze(m, s, 1);
        if (!si.ok) continue;
        m->par = si.par;
        int score = (si.par < minPar) ? minPar - si.par : (si.par > maxPar ? si.par - maxPar : 0);
        if (score == 0) return 1;
        if (score < bestScore) { bestScore = score; g_best = *m; haveBest = 1; }
    }
    if (haveBest) { *m = g_best; return 0; }
    /* last resort: a plain maze with no mechanics (always solvable) */
    for (int attempt = 0; attempt < 30; attempt++) {
        LevelSpec plain = *sp; plain.decoys = 0;
        Rng rg; RngSeed(&rg, seed + 99991ULL * (attempt + 1));
        CarveBase(m, &plain, &rg); AddLoops(m, &plain, &rg);
        if (PlaceEnds(m, &plain, &rg) <= 0) continue;
        PlaceItems(m, &rg, OB_COIN, plain.coins);
        PS s = { (short)m->sr, (short)m->sc, 0, 0 };
        SolveInfo si = SolveMaze(m, s, 1);
        if (si.ok) { m->par = si.par; return 0; }
    }
    return 0;
}

/* =====================================================================
   === 8. SOUND  (every effect and every music loop is synthesised in code,
                  so there are no audio files to ship)
   ===================================================================== */

#define WW_SR 22050
enum { SFX_STEP0, SFX_STEP1, SFX_STEP2, SFX_BUMP, SFX_COIN, SFX_CLOCK, SFX_KEY, SFX_DOOR, SFX_SWITCH, SFX_TELE,
       SFX_SLIDE, SFX_TRAP, SFX_WIN, SFX_LOSE, SFX_CLICK, SFX_BACK, SFX_LEVELUP, SFX_ACH, SFX_CHECK, SFX_WRONG,
       SFX_HINT, SFX_TICK, SFX_STAR, SFX_BUY, SFX_COUNT };

static Sound g_sfx[SFX_COUNT];
/* NOTE: raylib's Sound struct is { AudioStream stream; unsigned int frameCount; } - it has no "id" field.
   A sound that loaded has frameCount > 0, and that check works on every raylib version. */
static int SoundLoaded(Sound s) { return s.frameCount > 0; }
static void SoundFree(Sound *s) { if (SoundLoaded(*s)) { StopSound(*s); UnloadSound(*s); } memset(s, 0, sizeof(*s)); }
static Sound g_music;
static int g_musicTheme = -1, g_audioOK = 0, g_stepRot = 0;
static _Thread_local uint32_t g_nz = 12345u;   /* thread-local: the music is rendered on a worker thread */

static float NoiseF(void) { g_nz ^= g_nz << 13; g_nz ^= g_nz >> 17; g_nz ^= g_nz << 5; return (g_nz & 0xFFFF) / 32768.0f - 1.0f; }
static float Osc(int kind, float ph) {        /* ph in radians */
    switch (kind) {
        case 0: return sinf(ph);
        case 1: { float x = fmodf(ph / (2 * WW_PI), 1.0f); if (x < 0) x += 1; return 4.0f * fabsf(x - 0.5f) - 1.0f; }   /* triangle */
        case 2: return 0.75f * sinf(ph) + 0.25f * sinf(3 * ph);                                                        /* soft square-ish */
        default: return 0.6f * sinf(ph) + 0.25f * sinf(2 * ph) + 0.15f * sinf(3 * ph);                                 /* pad / buzz */
    }
}
/* add a tone: start t0, length dur, frequency glide f0->f1, volume, waveform, attack, decay rate, vibrato */
static void Tn(float *b, int n, float t0, float dur, float f0, float f1, float vol, int wave, float atk, float dec, float vib) {
    int s0 = (int)(t0 * WW_SR), cnt = (int)(dur * WW_SR); float ph = 0;
    for (int i = 0; i < cnt && s0 + i < n; i++) {
        if (s0 + i < 0) continue;
        float t = (float)i / WW_SR, u = (float)i / cnt, f = f0 + (f1 - f0) * u;
        if (vib > 0) f *= 1.0f + vib * sinf(2 * WW_PI * 5.5f * t);
        ph += 2 * WW_PI * f / WW_SR;
        float env = (atk > 0 && t < atk) ? t / atk : 1.0f;
        env *= expf(-dec * t);
        float tail = (float)(cnt - i) / (0.006f * WW_SR); if (tail < 1) env *= tail;        /* no click at the end */
        b[s0 + i] += vol * env * Osc(wave, ph);
    }
}
/* add filtered noise (lp: 0..1, higher = brighter) */
static void Ns(float *b, int n, float t0, float dur, float vol, float lp, float atk, float dec) {
    int s0 = (int)(t0 * WW_SR), cnt = (int)(dur * WW_SR); float y = 0;
    for (int i = 0; i < cnt && s0 + i < n; i++) {
        float t = (float)i / WW_SR; y += lp * (NoiseF() - y);
        float env = (atk > 0 && t < atk) ? t / atk : 1.0f; env *= expf(-dec * t);
        float tail = (float)(cnt - i) / (0.006f * WW_SR); if (tail < 1) env *= tail;
        b[s0 + i] += vol * env * y * 1.6f;
    }
}
static float Midi(float m) { return 440.0f * powf(2.0f, (m - 69.0f) / 12.0f); }

static Sound MakeSound(float *b, int n, float peak) {
    float mx = 1e-6f; for (int i = 0; i < n; i++) if (fabsf(b[i]) > mx) mx = fabsf(b[i]);
    float g = peak / mx; if (g > 3.0f) g = 3.0f;
    short *pcm = (short *)malloc((size_t)n * sizeof(short));
    for (int i = 0; i < n; i++) { float v = b[i] * g; if (v > 0.98f) v = 0.98f; if (v < -0.98f) v = -0.98f; pcm[i] = (short)(v * 32767.0f); }
    Wave w; w.frameCount = (unsigned)n; w.sampleRate = WW_SR; w.sampleSize = 16; w.channels = 1; w.data = pcm;
    Sound s = LoadSoundFromWave(w);
    free(pcm); return s;
}

static void BuildStep(int slot, int surface, int variant) {
    int n = (int)(0.12f * WW_SR); float *b = (float *)calloc((size_t)n, sizeof(float));
    float lp[5] = { 0.16f, 0.45f, 0.9f, 0.5f, 0.85f };   /* grass, stone, ice/glass, sand, metal */
    float pit = 1.0f + 0.12f * variant;
    Tn(b, n, 0, 0.07f, 150 * pit, 70, 0.55f, 0, 0.002f, 38, 0);
    Ns(b, n, 0, 0.05f, 0.5f, lp[surface % 5], 0.001f, 45);
    if (surface == 2) Tn(b, n, 0, 0.05f, 2200 * pit, 1500, 0.12f, 0, 0.001f, 60, 0);
    if (surface == 4) Tn(b, n, 0, 0.05f, 900 * pit, 700, 0.15f, 2, 0.001f, 50, 0);
    if (g_audioOK) { SoundFree(&g_sfx[slot]); g_sfx[slot] = MakeSound(b, n, 0.5f); }
    free(b);
}
static void BuildSfx(int id) {
    int n = (int)(0.9f * WW_SR); float *b = (float *)calloc((size_t)n, sizeof(float)); float dur = 0.3f; float peak = 0.8f;
    switch (id) {
        case SFX_BUMP:   Tn(b, n, 0, 0.1f, 95, 55, 0.7f, 0, 0.002f, 30, 0); Ns(b, n, 0, 0.06f, 0.3f, 0.2f, 0.001f, 40); dur = 0.12f; peak = 0.55f; break;
        case SFX_COIN:   Tn(b, n, 0, 0.08f, 988, 988, 0.5f, 2, 0.002f, 8, 0); Tn(b, n, 0.07f, 0.2f, 1319, 1319, 0.5f, 2, 0.002f, 12, 0); dur = 0.28f; break;
        case SFX_CLOCK:  Tn(b, n, 0, 0.1f, 660, 660, 0.5f, 1, 0.002f, 12, 0); Tn(b, n, 0.09f, 0.1f, 880, 880, 0.5f, 1, 0.002f, 12, 0); Tn(b, n, 0.18f, 0.22f, 1175, 1175, 0.5f, 1, 0.002f, 10, 0); dur = 0.42f; break;
        case SFX_KEY:    { float nt[4] = { 523, 659, 784, 1047 }; for (int i = 0; i < 4; i++) Tn(b, n, i * 0.065f, 0.2f, nt[i], nt[i], 0.45f, 1, 0.002f, 9, 0); dur = 0.45f; break; }
        case SFX_DOOR:   Tn(b, n, 0, 0.25f, 190, 90, 0.6f, 2, 0.004f, 8, 0); Ns(b, n, 0, 0.2f, 0.3f, 0.3f, 0.01f, 12); Tn(b, n, 0.1f, 0.15f, 1040, 1040, 0.3f, 0, 0.002f, 14, 0); dur = 0.4f; break;
        case SFX_SWITCH: Tn(b, n, 0, 0.04f, 300, 200, 0.5f, 0, 0.001f, 40, 0); Tn(b, n, 0.04f, 0.16f, 440, 700, 0.4f, 2, 0.004f, 10, 0); dur = 0.25f; break;
        case SFX_TELE:   Tn(b, n, 0, 0.2f, 300, 1500, 0.4f, 0, 0.01f, 3, 0.02f); Tn(b, n, 0.17f, 0.25f, 1500, 380, 0.35f, 0, 0.01f, 5, 0.02f); dur = 0.45f; break;
        case SFX_SLIDE:  Ns(b, n, 0, 0.3f, 0.35f, 0.55f, 0.06f, 5); Tn(b, n, 0, 0.28f, 1900, 900, 0.07f, 0, 0.05f, 5, 0); dur = 0.32f; peak = 0.5f; break;
        case SFX_TRAP:   Tn(b, n, 0, 0.3f, 240, 70, 0.55f, 3, 0.002f, 8, 0); Ns(b, n, 0, 0.22f, 0.5f, 0.85f, 0.001f, 14); dur = 0.35f; break;
        case SFX_WIN:    { float nt[6] = { 523, 659, 784, 1047, 1319, 1568 }; for (int i = 0; i < 6; i++) Tn(b, n, i * 0.09f, 0.35f, nt[i], nt[i], 0.35f, 1, 0.003f, 5, 0); Tn(b, n, 0.54f, 0.35f, 1047, 1047, 0.3f, 2, 0.01f, 4, 0); Tn(b, n, 0.54f, 0.35f, 1319, 1319, 0.25f, 2, 0.01f, 4, 0); dur = 0.9f; break; }
        case SFX_LOSE:   { float nt[4] = { 392, 349, 294, 220 }; for (int i = 0; i < 4; i++) Tn(b, n, i * 0.17f, 0.3f, nt[i], nt[i] * 0.98f, 0.45f, 1, 0.004f, 6, 0.01f); dur = 0.85f; peak = 0.6f; break; }
        case SFX_CLICK:  Tn(b, n, 0, 0.04f, 900, 700, 0.5f, 0, 0.001f, 60, 0); Ns(b, n, 0, 0.012f, 0.2f, 0.8f, 0.0005f, 100); dur = 0.05f; peak = 0.45f; break;
        case SFX_BACK:   Tn(b, n, 0, 0.07f, 640, 420, 0.5f, 0, 0.001f, 40, 0); dur = 0.08f; peak = 0.45f; break;
        case SFX_LEVELUP:{ float nt[5] = { 523, 659, 784, 1047, 1319 }; for (int i = 0; i < 5; i++) Tn(b, n, i * 0.08f, i == 4 ? 0.5f : 0.15f, nt[i], nt[i], 0.4f, 1, 0.003f, i == 4 ? 3.5f : 8, i == 4 ? 0.01f : 0); dur = 0.88f; break; }
        case SFX_ACH:    Tn(b, n, 0, 0.14f, 784, 784, 0.45f, 2, 0.003f, 8, 0); Tn(b, n, 0.11f, 0.2f, 1047, 1047, 0.45f, 2, 0.003f, 7, 0); Tn(b, n, 0.22f, 0.4f, 1568, 1568, 0.3f, 0, 0.003f, 5, 0); dur = 0.65f; break;
        case SFX_CHECK:  Tn(b, n, 0, 0.12f, 659, 659, 0.45f, 1, 0.002f, 9, 0); Tn(b, n, 0.1f, 0.25f, 988, 988, 0.45f, 1, 0.002f, 8, 0); dur = 0.4f; break;
        case SFX_WRONG:  Tn(b, n, 0, 0.3f, 150, 130, 0.5f, 3, 0.004f, 3, 0); Tn(b, n, 0, 0.3f, 158, 138, 0.4f, 3, 0.004f, 3, 0); dur = 0.32f; peak = 0.6f; break;
        case SFX_HINT:   { Rng r; RngSeed(&r, 77); for (int i = 0; i < 6; i++) Tn(b, n, i * 0.05f, 0.14f, 1500 + RngF(&r) * 1800, 2600, 0.3f, 0, 0.002f, 12, 0); dur = 0.45f; peak = 0.55f; break; }
        case SFX_TICK:   Tn(b, n, 0, 0.04f, 1100, 1000, 0.5f, 0, 0.001f, 55, 0); dur = 0.05f; peak = 0.5f; break;
        case SFX_STAR:   Tn(b, n, 0, 0.3f, 880, 880, 0.4f, 0, 0.003f, 7, 0); Tn(b, n, 0, 0.3f, 1760, 1760, 0.2f, 0, 0.003f, 9, 0); dur = 0.32f; break;
        case SFX_BUY:    { float nt[3] = { 784, 988, 1319 }; for (int i = 0; i < 3; i++) Tn(b, n, i * 0.07f, 0.22f, nt[i], nt[i], 0.42f, 2, 0.003f, 9, 0); dur = 0.4f; break; }
        default: break;
    }
    if (g_audioOK) { SoundFree(&g_sfx[id]); g_sfx[id] = MakeSound(b, (int)(dur * WW_SR), peak); }
    free(b);
}

/* ---------- procedural music: each theme has a scale, tempo, chord loop, drums and an ambience ---------- */
static const int SCALES[6][7] = { {0,2,4,7,9,12,14}, {0,3,5,7,10,12,15}, {0,2,3,5,7,9,10}, {0,2,3,5,7,8,11}, {0,2,4,6,7,9,11}, {0,1,3,5,7,8,10} };
static const int SCALEN[6] = { 5, 5, 7, 7, 7, 7 };
static const int PROGS[8][4] = { {0,3,4,3}, {0,5,3,4}, {0,2,3,4}, {0,4,5,3}, {0,3,5,4}, {0,2,4,3}, {0,5,4,2}, {0,1,3,2} };
static float ScaleMidi(int sc, int deg, int root) {
    int nn = SCALEN[sc], oct = deg >= 0 ? deg / nn : -((-deg + nn - 1) / nn), idx = deg - oct * nn;
    return (float)(root + 12 * oct + SCALES[sc][idx]);
}

/* Renders one music loop into a float buffer (pure maths - safe to run on a worker thread). Caller frees. */
static float *MusicRender(int theme, int *outN) {
    const Theme *T = &THEMES[theme];
    float spb = 60.0f / T->bpm; int beats = 32, n = (int)(beats * spb * WW_SR);
    float *b = (float *)calloc((size_t)n, sizeof(float));
    Rng r; RngSeed(&r, 4242 + theme * 97);
    int sc = T->scale, root = T->root;
    for (int bar = 0; bar < 8; bar++) {
        float t0 = bar * 4 * spb; int deg = PROGS[T->prog][bar & 3] + ((bar >= 4 && (bar & 3) == 3) ? 1 : 0);
        for (int k = 0; k < 3; k++) {                                     /* pad chord */
            float f = Midi(ScaleMidi(sc, deg + 2 * k, root));
            Tn(b, n, t0, 4 * spb + 0.3f, f, f, 0.055f, 3, 0.5f, 0.35f, 0.004f);
            Tn(b, n, t0, 4 * spb + 0.3f, f * 1.004f, f * 1.004f, 0.04f, 0, 0.6f, 0.35f, 0);
        }
        float fb = Midi(ScaleMidi(sc, deg, root - 12));                    /* bass */
        int bassPat = T->perc == 4 ? 0xF : (T->perc == 0 ? 0x5 : 0x9);
        for (int q = 0; q < 4; q++) if (bassPat & (1 << q)) Tn(b, n, t0 + q * spb, spb * 0.9f, fb, fb, 0.2f, 1, 0.005f, 4.5f, 0);
        int arpStep[8] = { 0, 2, 4, 2, 5, 4, 2, 1 };                       /* arpeggio (plucks) */
        int pv = RngInt(&r, 2);
        for (int s = 0; s < 8; s++) {
            if (T->perc == 0 && (s & 1) && RngF(&r) < 0.5f) continue;
            float f = Midi(ScaleMidi(sc, deg + arpStep[(s + pv) & 7], root + 12));
            Tn(b, n, t0 + s * spb * 0.5f, 0.4f, f, f, 0.06f, 1, 0.002f, 8, 0);
        }
        int md = deg + 4;                                                  /* melody: a few notes per bar */
        for (int s = 0; s < 8; s++) {
            if (RngF(&r) < 0.55f) continue;
            md += RngRange(&r, -2, 2); md = Clampi(md, deg + 1, deg + 9);
            float f = Midi(ScaleMidi(sc, md, root + 24)), len = spb * (RngF(&r) < 0.3f ? 1.5f : 0.7f);
            Tn(b, n, t0 + s * spb * 0.5f, len, f, f, 0.085f, 0, 0.01f, 3.2f, 0.006f);
        }
        for (int q = 0; q < 8; q++) {                                      /* percussion */
            float t = t0 + q * spb * 0.5f; int on = !(q & 1);
            switch (T->perc) {
                case 1: if (q & 1) Ns(b, n, t, 0.03f, 0.05f, 0.95f, 0.001f, 60); if (q == 0 || q == 4) Tn(b, n, t, 0.05f, 900, 800, 0.05f, 0, 0.001f, 50, 0); break;
                case 2: if (q == 0 || q == 4) Tn(b, n, t, 0.16f, 110, 42, 0.3f, 0, 0.002f, 16, 0); if (q == 3 || q == 7) Ns(b, n, t, 0.05f, 0.04f, 0.6f, 0.001f, 40); break;
                case 3: Ns(b, n, t, 0.04f, 0.035f, 0.85f, 0.002f, 50); break;
                case 4: if (on) Tn(b, n, t, 0.12f, 130, 45, 0.28f, 0, 0.002f, 18, 0); if (q & 1) Ns(b, n, t, 0.03f, 0.05f, 0.95f, 0.001f, 70); if (q == 2 || q == 6) Ns(b, n, t, 0.09f, 0.1f, 0.5f, 0.001f, 30); break;
                default: break;
            }
        }
    }
    float loopT = beats * spb;                                             /* ambience layer */
    switch (T->ambSnd) {
        case 0: for (float t = 0.5f; t < loopT - 0.5f; t += 1.2f + RngF(&r) * 2.2f) { float f = 2300 + RngF(&r) * 900; for (int k = 0; k < 3; k++) Tn(b, n, t + k * 0.09f, 0.07f, f, f + 700, 0.03f, 0, 0.005f, 20, 0.02f); } break;
        case 1: for (float t = 0.7f; t < loopT - 0.5f; t += 0.9f + RngF(&r) * 2.5f) Tn(b, n, t, 0.14f, 1300, 650, 0.05f, 0, 0.002f, 22, 0); break;
        case 2: Tn(b, n, 0, loopT, Midi((float)(root - 24)), Midi((float)(root - 24)), 0.05f, 0, 1.0f, 0, 0.003f); for (float t = 1; t < loopT - 1; t += 2 + RngF(&r) * 3) Tn(b, n, t, 1.0f, 3000 + RngF(&r) * 1500, 3000, 0.012f, 0, 0.3f, 3, 0.01f); break;
        case 3: for (float t = 0; t < loopT - 2; t += 4) Ns(b, n, t, 3.6f, 0.04f, 0.06f, 1.5f, 0.6f); for (float t = 2; t < loopT - 1; t += 5 + RngF(&r) * 3) Tn(b, n, t, 0.5f, 1568, 1568, 0.02f, 0, 0.01f, 5, 0); break;
        case 4: Tn(b, n, 0, loopT, 55, 55, 0.035f, 3, 0.5f, 0, 0); for (float t = 0.3f; t < loopT - 0.3f; t += 0.4f + RngF(&r) * 1.6f) Tn(b, n, t, 0.05f, 1800 + RngF(&r) * 2600, 1800, 0.03f, 2, 0.001f, 30, 0); break;
        case 5: for (float t = 0; t < loopT - 2; t += 5) Ns(b, n, t, 4.4f, 0.05f, 0.18f, 1.8f, 0.5f); for (float t = 1; t < loopT - 2; t += 6) Tn(b, n, t, 2.5f, 1450, 1700, 0.012f, 0, 0.9f, 1.2f, 0.01f); break;
        case 6: for (float t = 0; t < loopT - 2; t += 6) Ns(b, n, t, 5.5f, 0.045f, 0.08f, 2.5f, 0.4f); break;
        default: Ns(b, n, 0, loopT, 0.07f, 0.03f, 0.5f, 0); for (float t = 0.4f; t < loopT - 0.3f; t += 0.3f + RngF(&r) * 1.4f) Ns(b, n, t, 0.03f, 0.08f, 0.9f, 0.001f, 60); break;
    }
    int d = (int)(spb * 0.75f * WW_SR);                                       /* circular echo => loop stays seamless */
    for (int pass = 0; pass < 2; pass++) for (int i = 0; i < n; i++) b[i] += 0.28f * b[(i - d + n) % n];
    int fade = (int)(0.004f * WW_SR); for (int i = 0; i < fade; i++) { float g = (float)i / fade; b[i] *= g; b[n - 1 - i] *= g; }
    *outN = n;
    return b;
}
/* hand a rendered loop to the audio system (main thread only) and free the buffer */
static void MusicUse(int theme, float *b, int n) {
    if (g_audioOK) { SoundFree(&g_music); g_music = MakeSound(b, n, 0.85f); }
    g_musicTheme = theme;
    free(b);
}
static void BuildMusic(int theme) {
    int n = 0; float *b = MusicRender(theme, &n);
    if (b) MusicUse(theme, b, n);
}
/* a loop that the maze-builder thread already rendered for the next game */
static float *g_preMusic; static int g_preMusicN, g_preMusicTheme = -1;
static volatile int g_bg;                 /* 1 while the app is in the background */
static void AudioBackground(int bg) {     /* called from the Android lifecycle hook */
    g_bg = bg;
    if (!g_audioOK) return;
    if (bg) { if (SoundLoaded(g_music) && IsSoundPlaying(g_music)) StopSound(g_music); SetMasterVolume(0.0f); }
    else SetMasterVolume(1.0f);
}

static void AudioInit(void) {
    InitAudioDevice(); g_audioOK = IsAudioDeviceReady();
    if (!g_audioOK) return;
    SetMasterVolume(1.0f);
    for (int i = SFX_BUMP; i < SFX_COUNT; i++) BuildSfx(i);
    for (int i = 0; i < 3; i++) BuildStep(SFX_STEP0 + i, 0, i);
}
static void Sfx(int id) { if (g_audioOK && g_save.sfxVol > 0 && SoundLoaded(g_sfx[id])) { SetSoundVolume(g_sfx[id], g_save.sfxVol / 10.0f); SetSoundPitch(g_sfx[id], 1.0f); PlaySound(g_sfx[id]); } }
static void SfxPitch(int id, float pitch) { if (g_audioOK && g_save.sfxVol > 0 && SoundLoaded(g_sfx[id])) { SetSoundVolume(g_sfx[id], g_save.sfxVol / 10.0f); SetSoundPitch(g_sfx[id], pitch); PlaySound(g_sfx[id]); } }
static void SfxStep(void) { g_stepRot = (g_stepRot + 1) % 3; Sfx(SFX_STEP0 + g_stepRot); }
/* call once per frame: keeps the music looping, switches theme, follows the volume setting */
static void MusicUpdate(int wantTheme, int wantPlaying) {
    if (!g_audioOK) return;
    if (g_bg) wantPlaying = 0;
    if (!wantPlaying || g_save.musicVol == 0) { if (SoundLoaded(g_music) && IsSoundPlaying(g_music)) StopSound(g_music); return; }
    if (wantTheme != g_musicTheme) {
        if (g_preMusic && g_preMusicTheme == wantTheme) { MusicUse(wantTheme, g_preMusic, g_preMusicN); g_preMusic = NULL; g_preMusicTheme = -1; }
        else BuildMusic(wantTheme);
        for (int i = 0; i < 3; i++) BuildStep(SFX_STEP0 + i, THEMES[wantTheme].surface, i);
    }
    if (SoundLoaded(g_music)) {
        SetSoundVolume(g_music, g_save.musicVol / 10.0f * 0.55f);
        if (!IsSoundPlaying(g_music)) PlaySound(g_music);
    }
}

/* =====================================================================
   === 8b. ADS / PURCHASES / VIBRATION  (hooks - swap in your SDK here)
   ===================================================================== */

typedef enum { REWARD_HINT, REWARD_ATTEMPT, REWARD_DOUBLE, REWARD_COINS } AdReward;
typedef struct { int active, kind; float t; AdReward what; } AdState;   /* kind 0 = rewarded, 1 = interstitial */
static AdState g_ad;
static void Ads_Granted(AdReward r);     /* implemented in section 9 - call this from your SDK's "user earned reward" callback */

static int Ads_RewardedReady(void) { return WW_SIMULATE_ADS; }
static void Ads_ShowRewarded(AdReward r) {
#if WW_SIMULATE_ADS
    g_ad.active = 1; g_ad.kind = 0; g_ad.t = 0; g_ad.what = r;      /* fake 3 second ad, see DrawAdOverlay() */
#else
    /* TODO: call your ad SDK here, and when the user has earned the reward call Ads_Granted(r); */
    (void)r;
#endif
}
static void Ads_AfterGame(void) {           /* call when a game ends: shows an interstitial every 3rd game */
    if (g_save.noAds) return;
    if (++g_save.gamesSinceAd >= 3) {
        g_save.gamesSinceAd = 0;
#if WW_SIMULATE_INTERSTITIAL
        g_ad.active = 1; g_ad.kind = 1; g_ad.t = 0;
#endif
        /* TODO real SDK: show an interstitial here */
    }
}
static int Ads_BannerPx(float S) { return (WW_RESERVE_BANNER && !g_save.noAds && !g_hideBannerNow) ? (int)(WW_BANNER_DP * S) : 0; }
static void Billing_Buy(int product) {
#if WW_IAP_ENABLED
    /* TODO: start the purchase with your billing SDK; on success set g_save.noAds = 1 (product 0) or g_save.packs |= 1 (product 1) and SaveStore() */
#endif
    (void)product;
}

#if WW_HAPTICS_JNI && WW_ANDROID
static int g_hapticDead;                    /* set after the first failure: vibration is then switched off for good */
static void Haptic(int ms) {
    if (!g_save.haptics || g_hapticDead) return;
    struct android_app *app = WWApp(); if (!app || !app->activity || !app->activity->vm) return;
    JavaVM *vm = app->activity->vm; JNIEnv *env = NULL; int attached = 0;
    if ((*vm)->GetEnv(vm, (void **)&env, JNI_VERSION_1_6) != JNI_OK) {
        if ((*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK || !env) { g_hapticDead = 1; return; }
        attached = 1;
    }
    jobject act = app->activity->clazz; jclass cls = (*env)->GetObjectClass(env, act);
    jmethodID getSys = cls ? (*env)->GetMethodID(env, cls, "getSystemService", "(Ljava/lang/String;)Ljava/lang/Object;") : NULL;
    if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); getSys = NULL; }
    if (getSys) {
        jstring name = (*env)->NewStringUTF(env, "vibrator");
        jobject vib = (*env)->CallObjectMethod(env, act, getSys, name);
        if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); vib = NULL; }
        if (vib) {
            jclass vc = (*env)->GetObjectClass(env, vib);
            jmethodID v = vc ? (*env)->GetMethodID(env, vc, "vibrate", "(J)V") : NULL;
            if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); v = NULL; }
            if (v) { (*env)->CallVoidMethod(env, vib, v, (jlong)ms); if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); g_hapticDead = 1; } }
            else g_hapticDead = 1;
            if (vc) (*env)->DeleteLocalRef(env, vc);
            (*env)->DeleteLocalRef(env, vib);
        } else g_hapticDead = 1;
        if (name) (*env)->DeleteLocalRef(env, name);
    } else g_hapticDead = 1;
    if (cls) (*env)->DeleteLocalRef(env, cls);
    if (attached) (*vm)->DetachCurrentThread(vm);
}
#else
static void Haptic(int ms) { (void)ms; }   /* desktop / disabled: nothing happens */
#endif

/* =====================================================================
   === 9. EFFECTS  (screen layout, particles, floating text, toasts, shake)
   ===================================================================== */

enum { IC_COIN, IC_STAR, IC_HEART, IC_CLOCK, IC_PAUSE, IC_PLAY, IC_BULB, IC_FLAG, IC_MAP, IC_SCROLL, IC_GEAR, IC_TROPHY,
       IC_CART, IC_CHART, IC_HELP, IC_BACK, IC_KEY, IC_LOCK, IC_CHECK, IC_CROSS, IC_PLUS, IC_MINUS, IC_HOME, IC_SKULL,
       IC_BOLT, IC_FLAME, IC_LOCATE, IC_NONE };

static float g_t, g_dt;                    /* animation clock, last frame time */
static int   g_W, g_H, g_land;             /* screen size, landscape? */
static float g_S, g_safeT, g_safeB, g_bannerH;
static float U(float v) { return v * g_S; }/* design units -> pixels (a 390-unit wide phone in portrait) */

static void LayoutUpdate(void) {
    g_W = GetScreenWidth(); g_H = GetScreenHeight(); g_land = g_W > g_H;
    g_S = Clampf((float)Mini(g_W, g_H) / 390.0f, 0.6f, 4.5f);
    g_safeT = WW_SAFE_TOP_DP * g_S; g_safeB = WW_SAFE_BOTTOM_DP * g_S;
    g_bannerH = (float)Ads_BannerPx(g_S);
}

typedef struct { float x, y, vx, vy, life, max, size, rot, vr, grav; Color c; uint8_t kind, space; } Particle;   /* space 0 = maze (cell units), 1 = screen pixels */
enum { PK_DOT, PK_SPARK, PK_CONF, PK_RING, PK_STAR };
#define MAXP 700
static Particle g_p[MAXP]; static int g_np;

static void PAdd(int space, int kind, float x, float y, float vx, float vy, float life, float size, Color c, float grav) {
    if (g_np >= MAXP) return;
    Particle *p = &g_p[g_np++];
    p->x = x; p->y = y; p->vx = vx; p->vy = vy; p->life = p->max = life; p->size = size; p->rot = Rf(0, 360); p->vr = Rf(-360, 360);
    p->grav = grav; p->c = c; p->kind = (uint8_t)kind; p->space = (uint8_t)space;
}
static void FxBurst(int space, float x, float y, int n, Color c, float speed, float size, float life, int kind) {
    for (int i = 0; i < n; i++) { float a = Rf(0, 2 * WW_PI), s = speed * Rf(0.4f, 1.0f); PAdd(space, kind, x, y, cosf(a) * s, sinf(a) * s, life * Rf(0.7f, 1.1f), size * Rf(0.6f, 1.2f), c, 0); }
}
static void FxRing(int space, float x, float y, Color c, float size) { PAdd(space, PK_RING, x, y, 0, 0, 0.55f, size, c, 0); }
static void FxConfetti(void) {
    static const unsigned pal[6] = { 0xff5a5f, 0xffd23f, 0x3ddc84, 0x4da3ff, 0xb46bff, 0xff9f43 };
    for (int i = 0; i < 130; i++) PAdd(1, PK_CONF, Rf(0, (float)g_W), -Rf(10, 0.5f * g_H), Rf(-70, 70) * g_S / 2.7f, Rf(160, 380) * g_S / 2.7f, 3.4f, U(Rf(4, 8)), Hx(pal[i % 6]), 0);
}
static void FxUpdate(float dt) {
    for (int i = 0; i < g_np; ) {
        Particle *p = &g_p[i]; p->life -= dt;
        if (p->life <= 0) { g_p[i] = g_p[--g_np]; continue; }
        p->x += p->vx * dt; p->y += p->vy * dt; p->vy += p->grav * dt; p->rot += p->vr * dt; i++;
    }
}

typedef struct { float x, y, life, max, size; char s[24]; Color c; uint8_t space; } FText;
#define MAXFT 24
static FText g_ft[MAXFT]; static int g_nft;
static void FloatText(int space, float x, float y, const char *s, Color c) {
    if (g_nft >= MAXFT) g_nft = MAXFT - 1;
    FText *f = &g_ft[g_nft++]; f->x = x; f->y = y; f->life = f->max = 1.1f; f->c = c; f->space = (uint8_t)space; snprintf(f->s, sizeof(f->s), "%s", s);
}
static void FTUpdate(float dt) {
    for (int i = 0; i < g_nft; ) { g_ft[i].life -= dt; if (g_ft[i].life <= 0) { g_ft[i] = g_ft[--g_nft]; continue; } i++; }
}

typedef struct { char s[96]; Color c; float life; int icon; } ToastMsg;
static ToastMsg g_toast[4]; static int g_ntoast;
static void Toast(const char *s, Color c, int icon) {
    if (g_ntoast >= 4) { memmove(&g_toast[0], &g_toast[1], sizeof(ToastMsg) * 3); g_ntoast = 3; }
    ToastMsg *t = &g_toast[g_ntoast++]; snprintf(t->s, sizeof(t->s), "%s", s); t->c = c; t->life = 3.2f; t->icon = icon;
}
static void ToastUpdate(float dt) {
    for (int i = 0; i < g_ntoast; ) { g_toast[i].life -= dt; if (g_toast[i].life <= 0) { memmove(&g_toast[i], &g_toast[i + 1], sizeof(ToastMsg) * (size_t)(g_ntoast - i - 1)); g_ntoast--; continue; } i++; }
}

static float g_shake;
static void Shake(float amt) { if (amt > g_shake) g_shake = amt; }

/* =====================================================================
   === 10. GAME SESSION  (a run = one maze being played; rules, timer, rewards)
   ===================================================================== */

enum { RS_PLAY, RS_WON, RS_TIMEOUT, RS_OVER };
typedef struct { float fr, fc, tr, tc, dur; int jump; } Seg;

typedef struct {
    Mode mode; int diff; LevelSpec spec; int theme, fog; uint64_t seed;
    Maze mz;
    PS ps; float vr, vc; int facing;                /* logical position + what you SEE (smoothly animated) */
    Seg seg[96]; int nseg, shead; float segT;       /* animation queue */
    float timeLeft, timeLimit, elapsed, gclock;
    int moves, coins, attemptsLeft, attemptsMax;
    int level, score;                               /* endless mode */
    uint8_t taken[MAXD][MAXD], seen[MAXD][MAXD], sealed[MAXD][MAXD];
    int hasCp; PS cp;
    int state; float stateT; int winPending;
    int hintOn; float hintT; HintPath hint; int hintsUsed;
    int cluesRead, trapsHit, fakeHits, practice, paused;
    float hitCool, nudgeT; int nudgeDir, lastTick;
    int overview, showClues; float lastMapTapT;
    int stars, xpGain, coinGain, rank, dailyNew, dailyStreakNow, bonusCoins, leveled, doubled;
    float usedTime;
    float camR, camC;
    float zoom, zoomCur;                            /* pinch zoom: 1 = normal size, smaller = zoomed out (zoomCur = what is drawn, eased) */
    int freeLook; float lookR, lookC;               /* 1 = the camera is parked where the player looked (not following the runner) */
} Run;
static Run g_run;

static int g_loading;                               /* frames of "Building maze..." to show before generating */
typedef struct { int pending; Mode mode; int diff, theme, fog; } StartReq;
static StartReq g_req;

static int PopCount(uint32_t v) { int n = 0; while (v) { n += (int)(v & 1u); v >>= 1; } return n; }
static void StatAdd(int st, int n) { g_save.stat[st] += n; }
static void StatMax(int st, int v) { if (v > g_save.stat[st]) g_save.stat[st] = v; }
static void AchCheck(void) {
    g_save.stat[ST_ITEMS] = OwnedCount(); g_save.stat[ST_LEVEL] = g_save.level;
    for (int i = 0; i < ACH_COUNT; i++)
        if (!(g_save.ach & (1u << i)) && g_save.stat[ACH[i].stat] >= ACH[i].target) {
            char b[96]; g_save.ach |= 1u << i; g_save.coins += ACH[i].reward;
            snprintf(b, sizeof(b), "Trophy: %s  +%d coins", ACH[i].name, ACH[i].reward);
            Toast(b, Hx(0xffd23f), IC_TROPHY); Sfx(SFX_ACH);
        }
}
static void AddXp(int n) {
    g_save.xp += n;
    while (g_save.xp >= XpNeeded(g_save.level)) {
        g_save.xp -= XpNeeded(g_save.level); g_save.level++; g_save.coins += 20;
        char b[64]; snprintf(b, sizeof(b), "LEVEL UP!  Level %d  +20 coins", g_save.level);
        Toast(b, Hx(0x7df9ff), IC_STAR); Sfx(SFX_LEVELUP); FxConfetti();
    }
}
static int RecordAdd(int diff, float time, int moves) {     /* returns rank 0..TOP_N-1 or -1 */
    Rec *b = g_save.best[diff]; int n = g_save.nbest[diff], pos = n;
    for (int i = 0; i < n; i++) if (time < b[i].time) { pos = i; break; }
    if (pos >= TOP_N) return -1;
    if (n < TOP_N) n++;
    for (int i = n - 1; i > pos; i--) b[i] = b[i - 1];
    b[pos].time = time; b[pos].moves = moves; b[pos].day = TodayNumber(); g_save.nbest[diff] = n;
    if (g_save.bestMoves[diff] == 0 || moves < g_save.bestMoves[diff]) g_save.bestMoves[diff] = moves;
    return pos;
}
static const char *TimeStr(float t) {
    static char b[4][16]; static int k; k = (k + 1) & 3;
    int s = (int)ceilf(t < 0 ? 0 : t); snprintf(b[k], 16, "%d:%02d", s / 60, s % 60); return b[k];
}

/* ---- special specs ---- */
static LevelSpec EndlessSpec(int level) {
    LevelSpec s = SPECS[DIFF_EASY]; int w = Clampi(12 + level * 2, 14, 46); float k = Clampf(level / 12.0f, 0, 1);
    s.name = "ENDLESS"; s.w = s.h = w; s.timeLimit = 70.0f + w * 7.5f; s.attempts = 3;
    s.keys = Mini(3, level / 3); s.sw = Mini(2, level / 5); s.tele = Mini(3, 1 + level / 4); s.ice = Mini(24, 3 + level * 2);
    s.spikes = Mini(24, 2 + level * 2); s.oneways = Mini(8, level / 2); s.movers = Mini(8, level / 2);
    s.decoys = level >= 4 ? Mini(2, (level - 1) / 3) : 0; s.coins = w * 2 / 3; s.clocks = 1 + level / 4; s.checks = level >= 6 ? Mini(3, level / 6) : 0;
    s.braid = Lerpf(0.18f, 0.07f, k); s.extra = 0.005f; s.rooms = Mini(6, 2 + level / 3); s.newest = Lerpf(0.68f, 0.82f, k);
    s.fogRadius = level >= 8 ? 6 : 0; s.baseXp = 20; s.baseCoins = 4; return s;
}
static LevelSpec DailySpec(void) {
    LevelSpec s = SPECS[DIFF_HARD]; s.name = "DAILY"; s.w = s.h = 30; s.timeLimit = 330; s.attempts = 3; s.decoys = 2;
    s.baseXp = 130; s.baseCoins = 30; return s;
}
static int DailyDone(void) { return g_save.dailyLast == TodayNumber(); }
static int DailyStreakShown(void) { int t = TodayNumber(); return (g_save.dailyLast >= t - 1) ? g_save.dailyStreak : 0; }
static int PickTheme(int sel) {
    if (sel >= 0) return sel;
    int owned[TH_COUNT], n = 0; for (int i = 0; i < TH_COUNT; i++) if (g_save.ownThemes & (1u << i)) owned[n++] = i;
    return n ? owned[(int)(RngNext(&g_fx) % (uint32_t)n)] : TH_FOREST;
}

/* ---- starting / restarting ---- */
static void RunReset(Run *r) {                      /* new attempt on the SAME maze */
    r->ps.r = (short)r->mz.sr; r->ps.c = (short)r->mz.sc; r->ps.keys = 0; r->ps.sw = 0;
    r->vr = (float)r->mz.sr; r->vc = (float)r->mz.sc; r->camR = r->vr; r->camC = r->vc; r->facing = DIR_DOWN;
    r->nseg = r->shead = 0; r->segT = 0;
    r->timeLeft = r->timeLimit; r->elapsed = 0; r->gclock = 0; r->moves = 0; r->coins = 0;
    memset(r->taken, 0, sizeof(r->taken)); memset(r->seen, 0, sizeof(r->seen)); memset(r->sealed, 0, sizeof(r->sealed));
    r->hasCp = 0; r->hintOn = 0; r->hintT = 0; r->cluesRead = 0; r->hitCool = 0; r->nudgeT = 0; r->lastTick = -1;
    r->state = RS_PLAY; r->stateT = 0; r->winPending = 0; r->overview = 0; r->showClues = 0; r->paused = 0; r->lastMapTapT = -10;
    r->rank = -1; r->doubled = 0; r->hintsUsed = 0;
    r->zoom = r->zoomCur = 1.0f; r->freeLook = 0; r->lookR = r->vr; r->lookC = r->vc;
    g_np = 0; g_nft = 0;
}
/* ---- building a maze can take a few seconds for the big sizes on a phone. On Android that work runs on a
   background thread, so the app keeps answering Android (no "App not responding" kill) and the loading
   spinner keeps turning. The next game's music is rendered by the same thread. ---- */
static Maze g_genMaze; static LevelSpec g_genSpec; static uint64_t g_genSeed; static int g_genTheme, g_genWantMusic;
static float *g_genMusic; static int g_genMusicN;
static volatile int g_genState;                     /* 0 idle, 1 running, 2 finished */
static int g_genWait;                               /* main loop: waiting for the builder to finish */
#if WW_ANDROID
static pthread_t g_genThread; static int g_genThreadValid;
#endif
static void GenWork(void) {
    GenerateLevel(&g_genMaze, &g_genSpec, g_genSeed);
    g_genMusic = NULL;
    if (g_genWantMusic) g_genMusic = MusicRender(g_genTheme, &g_genMusicN);
}
#if WW_ANDROID
static void *GenThreadMain(void *arg) { (void)arg; GenWork(); __atomic_store_n(&g_genState, 2, __ATOMIC_RELEASE); return NULL; }
#endif
static void GenLaunch(const LevelSpec *sp, uint64_t seed, int theme) {
    WW_LOG("WW: building maze %dx%d", sp->w, sp->h);
#if WW_ANDROID
    if (g_genThreadValid) { pthread_join(g_genThread, NULL); g_genThreadValid = 0; }
#endif
    g_genSpec = *sp; g_genSeed = seed; g_genTheme = theme;
    g_genWantMusic = g_audioOK && g_save.musicVol > 0 && theme != g_musicTheme;
    __atomic_store_n(&g_genState, 1, __ATOMIC_RELEASE);
#if WW_ANDROID
    {
        pthread_attr_t at; pthread_attr_init(&at); pthread_attr_setstacksize(&at, 2u * 1024u * 1024u);
        int rc = pthread_create(&g_genThread, &at, GenThreadMain, NULL); pthread_attr_destroy(&at);
        if (rc == 0) { g_genThreadValid = 1; return; }
        WW_LOG("WW: could not start the builder thread (%d) - building on the main thread", rc);
    }
#endif
    GenWork(); __atomic_store_n(&g_genState, 2, __ATOMIC_RELEASE);
}
static int GenFinished(void) { return __atomic_load_n(&g_genState, __ATOMIC_ACQUIRE) == 2; }
static void RunReset(Run *r);
static void GenApply(Run *r) {                      /* main thread only, after GenFinished() */
#if WW_ANDROID
    if (g_genThreadValid) { pthread_join(g_genThread, NULL); g_genThreadValid = 0; }
#endif
    r->mz = g_genMaze;
    r->timeLimit = r->spec.timeLimit; RunReset(r);
    if (g_genMusic) { if (g_preMusic) free(g_preMusic); g_preMusic = g_genMusic; g_preMusicN = g_genMusicN; g_preMusicTheme = g_genTheme; g_genMusic = NULL; }
    __atomic_store_n(&g_genState, 0, __ATOMIC_RELEASE);
    WW_LOG("WW: maze ready (par %d moves)", r->mz.par);
}
static void RunBegin(Mode mode, int diff, int theme, int fog) {
    Run *r = &g_run; int keepLives = 0; (void)keepLives;
    memset(r, 0, sizeof(*r)); r->mode = mode; r->diff = diff; r->practice = (mode == M_PRACTICE);
    r->fog = fog; r->level = 1;
    if (mode == M_DAILY) {
        int day = TodayNumber(); r->spec = DailySpec(); r->seed = (uint64_t)day * 7919u + 13u;
        r->theme = day % TH_COUNT; r->fog = (day % 4 == 0); r->diff = DIFF_HARD;
    } else if (mode == M_ENDLESS) {
        r->spec = EndlessSpec(1); r->seed = (uint64_t)time(NULL) * 1315423911u + 1u; r->theme = PickTheme(theme); r->fog = 0; r->diff = DIFF_MEDIUM;
    } else { r->spec = SPECS[diff]; r->seed = (uint64_t)time(NULL) * 2654435761u + (uint64_t)(RngNext(&g_fx)); r->theme = PickTheme(theme); }
    if (r->fog && r->spec.fogRadius == 0) r->spec.fogRadius = 5;
    r->attemptsMax = r->attemptsLeft = r->spec.attempts;
    StatAdd(ST_PLAYS, 1);
    GenLaunch(&r->spec, r->seed, r->theme);
}
static void RunNextEndless(Run *r) {
    r->level++; r->spec = EndlessSpec(r->level); r->seed = (uint64_t)time(NULL) * 1315423911u + (uint64_t)r->level * 7919u;
    if (r->level % 5 == 0 && r->attemptsLeft < 5) r->attemptsLeft++;
    r->fog = r->spec.fogRadius > 0; r->theme = PickTheme(-1);
    GenLaunch(&r->spec, r->seed, r->theme); g_genWait = 1;     /* caller switches to the loading screen */
}
static void RunRetry(Run *r) { RunReset(r); }        /* same maze, fresh attempt */

/* ---- spikes: pop up and down on their own rhythm ---- */
static float SpikeH(float t, int r, int c) {
    float per = 2.6f, x = fmodf(t + (Hash2(r, c) % 1000) / 1000.0f * per, per);
    if (x < 1.2f) return 0; if (x < 1.5f) return (x - 1.2f) / 0.3f * 0.55f; if (x < 2.5f) return 1; return 1 - (x - 2.5f) / 0.1f;
}
static int SpikeUp(float t, int r, int c) { return SpikeH(t, r, c) >= 0.95f; }

/* ---- animation queue: the maze logic moves you instantly, the picture catches up ---- */
static void SegAdd(Run *r, float fr, float fc, float tr, float tc, float dur, int jump) {
    if (r->nseg >= 96) { r->nseg = r->shead = 0; }
    Seg *s = &r->seg[r->nseg++]; s->fr = fr; s->fc = fc; s->tr = tr; s->tc = tc; s->dur = dur; s->jump = jump;
}
static float SegQueued(const Run *r) { float t = 0; for (int i = r->shead; i < r->nseg; i++) t += r->seg[i].dur; return t - r->segT; }
static void AnimStep(Run *r, float dt) {
    if (r->nudgeT > 0) r->nudgeT -= dt;
    if (r->shead >= r->nseg) { r->nseg = r->shead = 0; r->segT = 0; return; }
    r->segT += dt;
    while (r->shead < r->nseg && r->segT >= r->seg[r->shead].dur) {
        Seg *s = &r->seg[r->shead]; r->vr = s->tr; r->vc = s->tc; r->segT -= s->dur; r->shead++;
    }
    if (r->shead < r->nseg) {
        Seg *s = &r->seg[r->shead]; float u = s->dur > 0 ? r->segT / s->dur : 1;
        if (s->jump) { if (u < 0.5f) { r->vr = s->fr; r->vc = s->fc; } else { r->vr = s->tr; r->vc = s->tc; } }
        else { r->vr = Lerpf(s->fr, s->tr, u); r->vc = Lerpf(s->fc, s->tc, u); }
    } else { r->nseg = r->shead = 0; r->segT = 0; }
}

static void RunTrap(Run *r, int cr, int cc, float when) {
    (void)when;
    if (r->hitCool > 0) return;
    r->hitCool = 1.0f; r->trapsHit++; StatAdd(ST_TRAPS, 1);
    if (!r->practice) { r->timeLeft -= 5; FloatText(0, cc + 0.5f, (float)cr, "-5s", Hx(0xff5a5f)); }
    else FloatText(0, cc + 0.5f, (float)cr, "OUCH", Hx(0xff5a5f));
    Sfx(SFX_TRAP); Shake(6); Haptic(40); FxBurst(0, cc + 0.5f, cr + 0.5f, 14, Hx(0xff5a5f), 3.5f, 0.10f, 0.5f, PK_SPARK);
}

static void RunHintRefresh(Run *r) {
    if (r->hintOn) { if (!SolveHint(&r->mz, r->ps, &r->hint)) r->hintOn = 0; }
}

/* one player move. Returns 1 if the player actually moved */
static int RunMove(Run *r, int dir) {
    if (r->state != RS_PLAY || r->paused || r->winPending || r->nseg - r->shead > 2) return 0;
    r->facing = dir;
    MoveEnv env = { r->gclock, (const uint8_t (*)[MAXD])r->sealed };
    PS old = r->ps, nx; StepPath sp;
    if (!TryStep(&r->mz, &old, dir, &env, &nx, &sp)) {
        static float s_lastBump = -9;
        if (g_t - s_lastBump > 0.28f) { Sfx(SFX_BUMP); Shake(1.6f); Haptic(8); s_lastBump = g_t; }
        r->nudgeT = 0.12f; r->nudgeDir = dir; return 0;
    }
    r->ps = nx; r->moves++; r->freeLook = 0;          /* moving = camera follows the runner again */
    float acc = SegQueued(r); int cr = old.r, cc = old.c, keys = old.keys, special = 0, ice = 0, jumped = 0;
    int slide = sp.n >= 2 && !sp.jump[sp.n - 1];
    float sd = slide ? 0.05f : 0.085f;
    for (int i = 0; i < sp.n; i++) {
        int nr = sp.r[i], nc = sp.c[i];
        if (sp.jump[i]) { SegAdd(r, (float)cr, (float)cc, (float)nr, (float)nc, 0.28f, 1); acc += 0.28f; cr = nr; cc = nc; jumped = 1; continue; }
        int e = r->mz.cell[cr][cc].e[dir];
        if (e == E_DOOR || e == E_GATE_ON || e == E_GATE_OFF) {
            Sfx(SFX_DOOR); special = 1;
            FxBurst(0, (cc + nc) / 2.0f + 0.5f, (cr + nr) / 2.0f + 0.5f, 10, e == E_DOOR ? Hx(0xffd23f) : Hx(0xb46bff), 2.5f, 0.09f, 0.5f, PK_DOT);
        }
        SegAdd(r, (float)cr, (float)cc, (float)nr, (float)nc, sd, 0); acc += sd;
        const Cell *cl = &r->mz.cell[nr][nc];
        if (cl->floor == FL_ICE) ice++;
        float wx = nc + 0.5f, wy = (float)nr;
        switch (cl->obj) {
            case OB_COIN: if (!r->taken[nr][nc]) { r->taken[nr][nc] = 1; r->coins++; StatAdd(ST_COINS, 1); Sfx(SFX_COIN); special = 1; FloatText(0, wx, wy, "+1", Hx(0xffd23f)); FxBurst(0, wx, nr + 0.5f, 8, Hx(0xffd23f), 2.2f, 0.07f, 0.45f, PK_STAR); } break;
            case OB_CLOCK: if (!r->taken[nr][nc]) { r->taken[nr][nc] = 1; if (!r->practice) r->timeLeft += 10; Sfx(SFX_CLOCK); special = 1; FloatText(0, wx, wy, "+10s", Hx(0x7df9ff)); FxBurst(0, wx, nr + 0.5f, 12, Hx(0x7df9ff), 2.6f, 0.07f, 0.55f, PK_DOT); } break;
            case OB_KEY: if (!(keys & (1 << cl->arg))) { keys |= 1 << cl->arg; StatAdd(ST_KEYS, 1); Sfx(SFX_KEY); special = 1; Haptic(15); FloatText(0, wx, wy, "KEY!", Hx(0xffd23f)); FxBurst(0, wx, nr + 0.5f, 12, Hx(0xffd23f), 2.8f, 0.08f, 0.6f, PK_STAR); } break;
            case OB_SWITCH: Sfx(SFX_SWITCH); special = 1; Haptic(15); FloatText(0, wx, wy, "CLICK", Hx(0xb46bff)); FxRing(0, wx, nr + 0.5f, Hx(0xb46bff), 0.9f); break;
            case OB_TELE: Sfx(SFX_TELE); special = 1; Haptic(20); StatAdd(ST_TELE, 1); FxRing(0, wx, nr + 0.5f, Hx(0x35e0ff), 1.0f); break;
            case OB_SPIKE: if (SpikeUp(r->gclock + acc, nr, nc)) RunTrap(r, nr, nc, acc); break;
            case OB_CLUE: if (!(r->cluesRead & (1 << cl->arg))) { r->cluesRead |= 1 << cl->arg; r->showClues = 1; Toast(r->mz.clue[cl->arg], Hx(0xffd9a0), IC_SCROLL); Sfx(SFX_HINT); special = 1; } break;
            default: break;
        }
        cr = nr; cc = nc;
    }
    if (ice) { StatAdd(ST_ICE, ice); Sfx(SFX_SLIDE); special = 1; }
    if (jumped) special = 1;
    if (!special) SfxStep();
    const Cell *end = &r->mz.cell[nx.r][nx.c];
    if (end->obj == OB_CHECK) {
        int first = !r->taken[nx.r][nx.c]; r->taken[nx.r][nx.c] = 1; r->cp = nx; r->hasCp = 1;
        if (first) { if (!r->practice) r->timeLeft += 5; Sfx(SFX_CHECK); Toast(r->practice ? "Checkpoint saved" : "Checkpoint saved  +5s", Hx(0x3ddc84), IC_FLAG); FxRing(0, nx.c + 0.5f, nx.r + 0.5f, Hx(0x3ddc84), 1.1f); }
    }
    if (end->obj == OB_FAKE && !r->sealed[nx.r][nx.c]) {                  /* wrong exit! collapses, you get bounced back */
        int pr = sp.n >= 2 ? sp.r[sp.n - 2] : old.r, pc = sp.n >= 2 ? sp.c[sp.n - 2] : old.c;
        r->sealed[nx.r][nx.c] = 1; r->fakeHits++;
        if (!r->practice) r->timeLeft -= 10;
        r->ps.r = (short)pr; r->ps.c = (short)pc;
        SegAdd(r, (float)nx.r, (float)nx.c, (float)pr, (float)pc, 0.14f, 0);
        Sfx(SFX_WRONG); Shake(7); Haptic(50);
        FloatText(0, nx.c + 0.5f, (float)nx.r, r->practice ? "FAKE EXIT!" : "FAKE!  -10s", Hx(0xff5a5f));
        FxBurst(0, nx.c + 0.5f, nx.r + 0.5f, 20, Hx(0xb0a0c0), 3.0f, 0.12f, 0.8f, PK_DOT);
    }
    if (end->obj == OB_EXIT) r->winPending = 1;
    if (r->hintOn) RunHintRefresh(r);
    return 1;
}

/* ---- result screens: stars, coins, xp, records, streak ---- */
static void RunWin(Run *r) {
    r->state = RS_WON; r->stateT = 0; r->usedTime = r->elapsed;
    float frac = r->timeLimit > 0 ? r->elapsed / r->timeLimit : 1.0f;
    r->stars = frac <= 0.40f ? 3 : (frac <= 0.65f ? 2 : 1);
    Sfx(SFX_WIN); Haptic(60); FxConfetti();
    r->xpGain = r->coinGain = r->bonusCoins = 0; r->rank = -1; r->dailyNew = 0;
    if (r->practice) { g_save.coins += 0; SaveStore(); return; }               /* practice: fun only, no rewards */
    const LevelSpec *sp = &r->spec;
    if (r->mode == M_ENDLESS) {
        r->xpGain = 20 + r->level * 8; r->coinGain = r->coins + 2 * r->level; r->score = r->level;
        StatMax(ST_ENDLESS_BEST, r->level); if (r->level > g_save.endlessBest) g_save.endlessBest = r->level;
    } else {
        float mult = 1.0f + (r->fog ? 0.3f : 0);
        r->xpGain = (int)(sp->baseXp * (0.7f + 0.15f * r->stars) * mult);
        r->coinGain = r->coins + (int)(sp->baseCoins * r->stars / 3.0f * mult + 0.5f);
        if (r->mode == M_DAILY) {
            r->xpGain = r->xpGain * 3 / 2; r->coinGain *= 2;
            int today = TodayNumber();
            if (g_save.dailyLast != today) {
                r->dailyNew = 1;
                g_save.dailyStreak = (g_save.dailyLast == today - 1) ? g_save.dailyStreak + 1 : 1;
                g_save.dailyLast = today; if (g_save.dailyStreak > g_save.dailyBestStreak) g_save.dailyBestStreak = g_save.dailyStreak;
                StatMax(ST_STREAK_BEST, g_save.dailyStreak); StatAdd(ST_DAILY_WINS, 1);
                int ms = g_save.dailyStreak; r->bonusCoins = ms == 3 ? 30 : ms == 7 ? 80 : ms == 14 ? 150 : ms == 30 ? 300 : 10;
            } else { r->xpGain /= 3; r->coinGain = r->coins; }       /* replaying today's daily: small reward only */
            if (g_save.dailyBestTime == 0 || r->elapsed < g_save.dailyBestTime) g_save.dailyBestTime = r->elapsed;
            r->dailyStreakNow = g_save.dailyStreak;
        } else r->rank = RecordAdd(r->diff, r->elapsed, r->moves);
    }
    if (r->mode != M_ENDLESS) {
        StatAdd(ST_WINS, 1);
        if (r->diff == DIFF_HARD) StatAdd(ST_HARD_WINS, 1);
        if (r->diff == DIFF_INSANE) StatAdd(ST_INSANE_WINS, 1);
        if (r->mode == M_CLASSIC && r->diff == DIFF_EASY && r->elapsed < 40) StatMax(ST_FAST_EASY, 1);
        if (r->stars == 3 && r->diff >= DIFF_HARD) StatMax(ST_3STAR_HARD, 1);
        if (r->fog && r->diff >= DIFF_HARD) StatMax(ST_FOG_WINS, 1);
        if (r->hintsUsed == 0 && r->diff >= DIFF_MEDIUM) StatAdd(ST_NOHINT, 1);
        if (r->attemptsMax > 1 && r->attemptsLeft == 1) StatMax(ST_LASTTRY, 1);
    } else StatAdd(ST_WINS, 1);
    if (r->mz.nfake > 0) StatAdd(ST_DECOY_WINS, 1);
    g_save.coins += r->coinGain + r->bonusCoins; int lv = g_save.level; AddXp(r->xpGain); r->leveled = g_save.level > lv;
    AchCheck(); SaveStore(); Ads_AfterGame();
}
static void RunTimeout(Run *r) {
    r->state = RS_TIMEOUT; r->stateT = 0; r->timeLeft = 0; r->attemptsLeft--; Sfx(SFX_LOSE); Haptic(80);
    if (r->attemptsLeft <= 0) { r->state = RS_OVER; r->score = r->level; Ads_AfterGame(); }
    g_save.coins += r->coins; StatAdd(ST_COINS, 0); AchCheck(); SaveStore();
}
static void RunResume(Run *r) {                     /* after a time-out: continue from the last checkpoint with some fresh time */
    if (!r->hasCp) return;
    r->freeLook = 0; r->ps = r->cp; r->vr = r->ps.r; r->vc = r->ps.c; r->nseg = r->shead = 0; r->segT = 0;
    r->timeLeft = r->timeLimit * 0.35f; r->state = RS_PLAY; r->stateT = 0; r->winPending = 0; r->hintOn = 0;
    r->lastTick = -1; Sfx(SFX_CHECK);
}

/* ---- helpers the buttons call ---- */
#define HINT_COST 25
static int RunHint(Run *r, int free) {
    if (r->state != RS_PLAY) return 0;
    if (!free && !r->practice) { if (g_save.coins < HINT_COST) return 0; g_save.coins -= HINT_COST; SaveStore(); }
    if (!SolveHint(&r->mz, r->ps, &r->hint)) return 0;
    r->hintOn = 1; r->hintT = 9.0f; r->hintsUsed++; Sfx(SFX_HINT); return 1;
}
static void RunRespawn(Run *r) {
    if (r->state != RS_PLAY) return;
    PS to = r->hasCp ? r->cp : (PS){ (short)r->mz.sr, (short)r->mz.sc, 0, 0 };
    if (!r->practice) r->timeLeft -= 10;
    r->freeLook = 0; r->ps = to; r->vr = to.r; r->vc = to.c; r->nseg = r->shead = 0; r->segT = 0; r->winPending = 0; r->hintOn = 0;
    Sfx(SFX_TELE); FxRing(0, to.c + 0.5f, to.r + 0.5f, Hx(0x7df9ff), 1.2f);
    if (!r->practice) FloatText(0, to.c + 0.5f, (float)to.r, "-10s", Hx(0xff5a5f));
}
static void Ads_Granted(AdReward what) {
    Run *r = &g_run;
    if (what == REWARD_HINT) { RunHint(r, 1); }
    else if (what == REWARD_ATTEMPT) { r->attemptsLeft = 1; RunRetry(r); }
    else if (what == REWARD_COINS) { g_save.coins += 50; SaveStore(); Sfx(SFX_BUY); Toast("+50 coins", Hx(0xffd23f), IC_COIN); }
    else if (what == REWARD_DOUBLE && !r->doubled) { r->doubled = 1; g_save.coins += r->coinGain; SaveStore(); Sfx(SFX_BUY); }
}

static void RunUpdate(Run *r, float dt) {
    if (r->paused) return;
    AnimStep(r, dt); r->stateT += dt;
    if (r->state != RS_PLAY) return;
    r->gclock += dt; r->elapsed += dt; r->hitCool -= dt;
    if (!r->practice) {
        r->timeLeft -= dt;
        int sec = (int)ceilf(r->timeLeft);
        if (r->timeLeft > 0 && r->timeLeft <= 10 && sec != r->lastTick) { r->lastTick = sec; Sfx(SFX_TICK); }
        if (r->timeLeft <= 0) { RunTimeout(r); return; }
    }
    const Cell *cl = &r->mz.cell[r->ps.r][r->ps.c];                     /* spikes rising under your feet */
    if (r->nseg == r->shead && cl->obj == OB_SPIKE && SpikeUp(r->gclock, r->ps.r, r->ps.c)) RunTrap(r, r->ps.r, r->ps.c, 0);
    if (r->hintOn) { r->hintT -= dt; if (r->hintT <= 0) r->hintOn = 0; }
    int R = r->spec.fogRadius > 0 ? r->spec.fogRadius : 5;               /* remember what you have seen */
    int r0 = Maxi(0, (int)r->vr - R - 1), r1 = Mini(r->mz.h - 1, (int)r->vr + R + 1), c0 = Maxi(0, (int)r->vc - R - 1), c1 = Mini(r->mz.w - 1, (int)r->vc + R + 1);
    for (int rr = r0; rr <= r1; rr++) for (int cc = c0; cc <= c1; cc++) if (Sq(rr - r->vr) + Sq(cc - r->vc) <= Sq((float)R)) r->seen[rr][cc] = 1;
    if (r->winPending && r->nseg == r->shead) RunWin(r);
}

/* =====================================================================
   === 11. DRAWING  (text, shapes, icons, characters, maze tiles, fog)
   ===================================================================== */

static Font g_font; static int g_fontOK;
static Texture2D g_logo; static int g_logoOK;

static void AssetsLoad(void) {
    /* desktop: files next to the exe (or in an assets/ folder next to it); Android: the project's assets/ folder */
    static const char *fontPaths[2] = { "font.ttf", "assets/font.ttf" }, *logoPaths[2] = { "logo.png", "assets/logo.png" };
    for (int i = 0; i < 2 && !g_fontOK; i++) {
        int n = 0; unsigned char *d = LoadFileData(fontPaths[i], &n);
        if (d && n > 0) {
            g_font = LoadFontFromMemory(".ttf", d, n, 72, NULL, 0); UnloadFileData(d);
            if (g_font.texture.id > 0) { SetTextureFilter(g_font.texture, TEXTURE_FILTER_BILINEAR); g_fontOK = 1; }
        }
    }
    if (!g_fontOK) g_font = GetFontDefault();
    for (int i = 0; i < 2 && !g_logoOK; i++) {
        g_logo = LoadTexture(logoPaths[i]);
        if (g_logo.id > 0) { SetTextureFilter(g_logo, TEXTURE_FILTER_BILINEAR); g_logoOK = 1; }
    }
}

/* ---- text: all UI text is plain ASCII ---- */
#define TXT_CY 0.66f
static float TextW(const char *s, float size) { return MeasureTextEx(g_font, s, size, size * 0.02f).x; }
static void DrawT(const char *s, float x, float y, float size, Color c) { DrawTextEx(g_font, s, (Vector2){ x, y }, size, size * 0.02f, c); }
static void DrawTC(const char *s, float cx, float cy, float size, Color c) { DrawT(s, cx - TextW(s, size) / 2, cy - size * TXT_CY, size, c); }
static void DrawTL(const char *s, float x, float cy, float size, Color c) { DrawT(s, x, cy - size * TXT_CY, size, c); }
static void DrawTR(const char *s, float rx, float cy, float size, Color c) { DrawT(s, rx - TextW(s, size), cy - size * TXT_CY, size, c); }
static void DrawTCS(const char *s, float cx, float cy, float size, Color c) { DrawTC(s, cx + size * 0.05f, cy + size * 0.07f, size, Rgba(0, 0, 0, (int)(c.a * 0.45f))); DrawTC(s, cx, cy, size, c); }
static void DrawTLS(const char *s, float x, float cy, float size, Color c) { DrawTL(s, x + size * 0.05f, cy + size * 0.07f, size, Rgba(0, 0, 0, (int)(c.a * 0.45f))); DrawTL(s, x, cy, size, c); }
static int WrapText(const char *s, float maxW, float size, char lines[][200], int maxLines) {
    int n = 0; char cur[260] = ""; const char *p = s;
    while (*p && n < maxLines) {
        char word[64]; int k = 0; while (*p && *p != ' ' && k < 63) word[k++] = *p++; word[k] = 0; while (*p == ' ') p++;
        char test[260]; snprintf(test, sizeof(test), "%.150s%s%.63s", cur, cur[0] ? " " : "", word);
        if (cur[0] && TextW(test, size) > maxW) { snprintf(lines[n++], 200, "%.199s", cur); snprintf(cur, sizeof(cur), "%.63s", word); }
        else snprintf(cur, sizeof(cur), "%.259s", test);
    }
    if (cur[0] && n < maxLines) snprintf(lines[n++], 200, "%.199s", cur);
    return n;
}
static float DrawWrap(const char *s, float x, float y, float maxW, float size, float lineH, Color c) {
    static char lines[16][200]; int n = WrapText(s, maxW, size, lines, 16);
    for (int i = 0; i < n; i++) DrawT(lines[i], x, y + i * lineH, size, c);
    return n * lineH;
}
static float WrapHeight(const char *s, float maxW, float size, float lineH) { static char lines[16][200]; return WrapText(s, maxW, size, lines, 16) * lineH; }

/* ---- shapes ---- */
static Rectangle Rc(float x, float y, float w, float h) { Rectangle r = { x, y, w, h }; return r; }
static Vector2 V2(float x, float y) { Vector2 v = { x, y }; return v; }
static void RRect(Rectangle r, float radius, Color c) {
    float m = r.width < r.height ? r.width : r.height; if (m <= 0) return;
    DrawRectangleRounded(r, Clampf(radius * 2 / m, 0, 1), 10, c);
}
static void Tri(Vector2 a, Vector2 b, Vector2 c, Color col) {      /* raylib only draws counter-clockwise triangles: fix winding here */
    float cr = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
    if (cr > 0) DrawTriangle(a, c, b, col); else DrawTriangle(a, b, c, col);
}
static void Circ(float x, float y, float r, Color c) { DrawCircleV(V2(x, y), r, c); }
static void Ln(float x0, float y0, float x1, float y1, float th, Color c) { DrawLineEx(V2(x0, y0), V2(x1, y1), th, c); }
static void Arc(float x, float y, float r0, float r1, float a0, float a1, Color c) { DrawRing(V2(x, y), r0, r1, a0, a1, 36, c); }
static void Glow(float x, float y, float r, Color c) { for (int i = 0; i < 6; i++) { float k = (6 - i) / 6.0f; Circ(x, y, r * (0.25f + 0.75f * k), Alpha(c, c.a / 255.0f * 0.11f)); } }
static void Poly(float cx, float cy, const float *pts, int n, float sc, Color c) {   /* convex fan of points around (cx,cy) */
    for (int i = 0; i < n; i++) { int j = (i + 1) % n; Tri(V2(cx, cy), V2(cx + pts[i * 2] * sc, cy + pts[i * 2 + 1] * sc), V2(cx + pts[j * 2] * sc, cy + pts[j * 2 + 1] * sc), c); }
}
static Color Hsv(float h, float s, float v) {
    h = fmodf(h, 360); if (h < 0) h += 360; float c = v * s, x = c * (1 - fabsf(fmodf(h / 60, 2) - 1)), m = v - c, r = 0, g = 0, b = 0;
    if (h < 60) { r = c; g = x; } else if (h < 120) { r = x; g = c; } else if (h < 180) { g = c; b = x; } else if (h < 240) { g = x; b = c; } else if (h < 300) { r = x; b = c; } else { r = c; b = x; }
    return Rgba((int)((r + m) * 255), (int)((g + m) * 255), (int)((b + m) * 255), 255);
}
static Color PlayerColor(int idx, float t) { return idx == COL_RAINBOW ? Hsv(t * 90, 0.65f, 1.0f) : Hx(COL_HEX[idx]); }

/* colour tables used by keys, gates, teleporters */
static const unsigned KEYC[3] = { 0xff5a5f, 0x3ddc84, 0x4da3ff };
static const unsigned SWC[2]  = { 0xffb02e, 0xb46bff };
static const unsigned TELC[4] = { 0x35e0ff, 0xff4fd8, 0xb7ff3d, 0xff9f43 };

/* ---- icons (drawn with shapes, so no image files needed) ---- */
static void DrawIcon(int id, float cx, float cy, float s, Color c) {
    float u = s / 2; Color d = Darker(c, 0.35f), w = Rgba(255, 255, 255, c.a);
    switch (id) {
        case IC_COIN: Circ(cx, cy, u, Darker(c, 0.3f)); Circ(cx, cy, u * 0.82f, c); Arc(cx, cy, u * 0.5f, u * 0.62f, 0, 360, Darker(c, 0.25f)); Ln(cx - u * 0.05f, cy - u * 0.28f, cx - u * 0.05f, cy + u * 0.28f, u * 0.16f, Darker(c, 0.25f)); break;
        case IC_STAR: { float p[20]; for (int i = 0; i < 10; i++) { float a = -WW_PI / 2 + i * WW_PI / 5, r = (i & 1) ? u * 0.45f : u; p[i * 2] = cosf(a) * r; p[i * 2 + 1] = sinf(a) * r; } Poly(cx, cy + u * 0.06f, p, 10, 1, c); break; }
        case IC_HEART: Circ(cx - u * 0.42f, cy - u * 0.25f, u * 0.5f, c); Circ(cx + u * 0.42f, cy - u * 0.25f, u * 0.5f, c); Tri(V2(cx - u * 0.9f, cy - u * 0.05f), V2(cx + u * 0.9f, cy - u * 0.05f), V2(cx, cy + u * 0.9f), c); break;
        case IC_CLOCK: Circ(cx, cy, u, c); Circ(cx, cy, u * 0.78f, Rgba(255, 255, 255, c.a)); Ln(cx, cy, cx, cy - u * 0.5f, u * 0.14f, d); Ln(cx, cy, cx + u * 0.36f, cy + u * 0.1f, u * 0.14f, d); break;
        case IC_PAUSE: RRect(Rc(cx - u * 0.6f, cy - u * 0.7f, u * 0.44f, u * 1.4f), u * 0.12f, c); RRect(Rc(cx + u * 0.16f, cy - u * 0.7f, u * 0.44f, u * 1.4f), u * 0.12f, c); break;
        case IC_PLAY: Tri(V2(cx - u * 0.5f, cy - u * 0.75f), V2(cx - u * 0.5f, cy + u * 0.75f), V2(cx + u * 0.75f, cy), c); break;
        case IC_BULB: Circ(cx, cy - u * 0.15f, u * 0.62f, c); Tri(V2(cx - u * 0.35f, cy + u * 0.3f), V2(cx + u * 0.35f, cy + u * 0.3f), V2(cx, cy + u * 0.6f), c); RRect(Rc(cx - u * 0.3f, cy + u * 0.5f, u * 0.6f, u * 0.28f), u * 0.1f, d); Ln(cx, cy - u * 0.8f, cx, cy - u, u * 0.1f, c); Ln(cx - u * 0.7f, cy - u * 0.65f, cx - u * 0.9f, cy - u * 0.85f, u * 0.1f, c); Ln(cx + u * 0.7f, cy - u * 0.65f, cx + u * 0.9f, cy - u * 0.85f, u * 0.1f, c); break;
        case IC_FLAG: Ln(cx - u * 0.5f, cy - u * 0.85f, cx - u * 0.5f, cy + u * 0.9f, u * 0.16f, d); Tri(V2(cx - u * 0.45f, cy - u * 0.85f), V2(cx + u * 0.85f, cy - u * 0.4f), V2(cx - u * 0.45f, cy + u * 0.05f), c); break;
        case IC_MAP: RRect(Rc(cx - u * 0.9f, cy - u * 0.7f, u * 1.8f, u * 1.4f), u * 0.15f, c); Ln(cx - u * 0.3f, cy - u * 0.7f, cx - u * 0.3f, cy + u * 0.7f, u * 0.1f, d); Ln(cx + u * 0.3f, cy - u * 0.7f, cx + u * 0.3f, cy + u * 0.7f, u * 0.1f, d); Circ(cx + u * 0.55f, cy - u * 0.1f, u * 0.14f, d); break;
        case IC_SCROLL: RRect(Rc(cx - u * 0.65f, cy - u * 0.75f, u * 1.3f, u * 1.5f), u * 0.12f, c); Circ(cx - u * 0.65f, cy - u * 0.75f, u * 0.2f, d); Circ(cx + u * 0.65f, cy + u * 0.75f, u * 0.2f, d); for (int i = 0; i < 3; i++) Ln(cx - u * 0.35f, cy - u * 0.35f + i * u * 0.4f, cx + u * 0.35f, cy - u * 0.35f + i * u * 0.4f, u * 0.1f, d); break;
        case IC_GEAR: for (int i = 0; i < 8; i++) DrawRectanglePro(Rc(cx, cy, u * 0.36f, u * 2.0f), V2(u * 0.18f, u), i * 45.0f, c); Circ(cx, cy, u * 0.72f, c); Circ(cx, cy, u * 0.3f, Rgba(0, 0, 0, 90)); break;
        case IC_TROPHY: Tri(V2(cx - u * 0.6f, cy - u * 0.75f), V2(cx + u * 0.6f, cy - u * 0.75f), V2(cx, cy + u * 0.3f), c); RRect(Rc(cx - u * 0.6f, cy - u * 0.8f, u * 1.2f, u * 0.3f), u * 0.1f, c); Arc(cx - u * 0.72f, cy - u * 0.4f, u * 0.28f, u * 0.44f, 90, 270, c); Arc(cx + u * 0.72f, cy - u * 0.4f, u * 0.28f, u * 0.44f, -90, 90, c); Ln(cx, cy + u * 0.2f, cx, cy + u * 0.6f, u * 0.2f, d); RRect(Rc(cx - u * 0.45f, cy + u * 0.55f, u * 0.9f, u * 0.3f), u * 0.08f, d); break;
        case IC_CART: RRect(Rc(cx - u * 0.75f, cy - u * 0.35f, u * 1.5f, u * 1.2f), u * 0.2f, c); Arc(cx, cy - u * 0.35f, u * 0.32f, u * 0.46f, 180, 360, c); Circ(cx - u * 0.3f, cy + u * 0.05f, u * 0.09f, d); Circ(cx + u * 0.3f, cy + u * 0.05f, u * 0.09f, d); break;
        case IC_CHART: RRect(Rc(cx - u * 0.8f, cy + u * 0.05f, u * 0.44f, u * 0.75f), u * 0.08f, c); RRect(Rc(cx - u * 0.22f, cy - u * 0.5f, u * 0.44f, u * 1.3f), u * 0.08f, c); RRect(Rc(cx + u * 0.36f, cy - u * 0.85f, u * 0.44f, u * 1.65f), u * 0.08f, c); break;
        case IC_HELP: Circ(cx, cy, u, c); DrawTC("?", cx, cy + u * 0.02f, u * 1.5f, Darker(c, 0.7f)); break;
        case IC_BACK: Ln(cx + u * 0.35f, cy - u * 0.75f, cx - u * 0.4f, cy, u * 0.3f, c); Ln(cx - u * 0.4f, cy, cx + u * 0.35f, cy + u * 0.75f, u * 0.3f, c); Circ(cx - u * 0.4f, cy, u * 0.15f, c); break;
        case IC_KEY: Arc(cx - u * 0.45f, cy, u * 0.24f, u * 0.5f, 0, 360, c); Ln(cx - u * 0.05f, cy, cx + u * 0.85f, cy, u * 0.22f, c); Ln(cx + u * 0.55f, cy, cx + u * 0.55f, cy + u * 0.4f, u * 0.2f, c); Ln(cx + u * 0.85f, cy, cx + u * 0.85f, cy + u * 0.32f, u * 0.2f, c); break;
        case IC_LOCK: Arc(cx, cy - u * 0.2f, u * 0.38f, u * 0.56f, 180, 360, d); Ln(cx - u * 0.47f, cy - u * 0.2f, cx - u * 0.47f, cy + u * 0.05f, u * 0.18f, d); Ln(cx + u * 0.47f, cy - u * 0.2f, cx + u * 0.47f, cy + u * 0.05f, u * 0.18f, d); RRect(Rc(cx - u * 0.7f, cy, u * 1.4f, u * 0.95f), u * 0.18f, c); Circ(cx, cy + u * 0.4f, u * 0.14f, Rgba(0, 0, 0, 150)); Ln(cx, cy + u * 0.4f, cx, cy + u * 0.68f, u * 0.12f, Rgba(0, 0, 0, 150)); break;
        case IC_CHECK: Ln(cx - u * 0.7f, cy, cx - u * 0.2f, cy + u * 0.55f, u * 0.32f, c); Ln(cx - u * 0.2f, cy + u * 0.55f, cx + u * 0.75f, cy - u * 0.55f, u * 0.32f, c); break;
        case IC_CROSS: Ln(cx - u * 0.65f, cy - u * 0.65f, cx + u * 0.65f, cy + u * 0.65f, u * 0.3f, c); Ln(cx + u * 0.65f, cy - u * 0.65f, cx - u * 0.65f, cy + u * 0.65f, u * 0.3f, c); break;
        case IC_PLUS: Ln(cx - u * 0.7f, cy, cx + u * 0.7f, cy, u * 0.3f, c); Ln(cx, cy - u * 0.7f, cx, cy + u * 0.7f, u * 0.3f, c); break;
        case IC_MINUS: Ln(cx - u * 0.7f, cy, cx + u * 0.7f, cy, u * 0.3f, c); break;
        case IC_HOME: Tri(V2(cx - u, cy - u * 0.05f), V2(cx + u, cy - u * 0.05f), V2(cx, cy - u * 0.95f), c); RRect(Rc(cx - u * 0.7f, cy - u * 0.1f, u * 1.4f, u * 0.95f), u * 0.1f, c); RRect(Rc(cx - u * 0.18f, cy + u * 0.3f, u * 0.36f, u * 0.55f), u * 0.06f, d); break;
        case IC_SKULL: Circ(cx, cy - u * 0.1f, u * 0.75f, c); RRect(Rc(cx - u * 0.42f, cy + u * 0.3f, u * 0.84f, u * 0.55f), u * 0.15f, c); Circ(cx - u * 0.28f, cy - u * 0.1f, u * 0.2f, Rgba(0, 0, 0, 200)); Circ(cx + u * 0.28f, cy - u * 0.1f, u * 0.2f, Rgba(0, 0, 0, 200)); break;
        case IC_BOLT: Tri(V2(cx + u * 0.15f, cy - u), V2(cx - u * 0.6f, cy + u * 0.1f), V2(cx + u * 0.05f, cy + u * 0.1f), c); Tri(V2(cx - u * 0.15f, cy + u), V2(cx + u * 0.6f, cy - u * 0.1f), V2(cx - u * 0.05f, cy - u * 0.1f), c); break;
        case IC_FLAME: Circ(cx, cy + u * 0.25f, u * 0.62f, c); Tri(V2(cx - u * 0.55f, cy + u * 0.05f), V2(cx + u * 0.55f, cy + u * 0.05f), V2(cx + u * 0.05f, cy - u), c); Circ(cx, cy + u * 0.4f, u * 0.3f, Rgba(255, 240, 160, c.a)); break;
        case IC_LOCATE: Arc(cx, cy, u * 0.5f, u * 0.74f, 0, 360, c); Circ(cx, cy, u * 0.24f, c); Ln(cx, cy - u, cx, cy - u * 0.5f, u * 0.17f, c); Ln(cx, cy + u * 0.5f, cx, cy + u, u * 0.17f, c); Ln(cx - u, cy, cx - u * 0.5f, cy, u * 0.17f, c); Ln(cx + u * 0.5f, cy, cx + u, cy, u * 0.17f, c); break;
        default: break;
    }
    (void)w;
}

/* ---- the seven playable characters ---- */
static void DrawCharacter(int ch, Color tint, float cx, float cy, float size, int facing, float t, float run, float alpha) {
    float u = size / 2, lx = (facing == DIR_RIGHT) - (facing == DIR_LEFT), ly = (facing == DIR_DOWN) - (facing == DIR_UP);
    float sw = sinf(t * 16) * run, bob = sinf(t * 3) * 0.03f * u * (1 - run);
    Color body = Alpha(tint, alpha), dark = Alpha(Darker(tint, 0.35f), alpha), light = Alpha(Lighter(tint, 0.45f), alpha);
    Color white = Rgba(255, 255, 255, (int)(255 * alpha)), black = Rgba(20, 22, 34, (int)(255 * alpha));
    if (ch != CH_GHOST) DrawEllipse((int)cx, (int)(cy + u * 0.88f), u * 0.6f, u * 0.16f, Rgba(0, 0, 0, (int)(70 * alpha)));
    cy += bob * u;
    switch (ch) {
        case CH_RUNNER: {                                                        /* the stickman from the logo */
            Ln(cx - u * 0.18f, cy + u * 0.35f, cx - u * 0.22f + sw * u * 0.3f, cy + u * 0.88f, u * 0.24f, dark);
            Ln(cx + u * 0.18f, cy + u * 0.35f, cx + u * 0.22f - sw * u * 0.3f, cy + u * 0.88f, u * 0.24f, dark);
            Ln(cx - u * 0.3f, cy + u * 0.0f, cx - u * 0.55f - sw * u * 0.2f, cy + u * 0.3f, u * 0.2f, body);
            Ln(cx + u * 0.3f, cy + u * 0.0f, cx + u * 0.55f + sw * u * 0.2f, cy + u * 0.3f, u * 0.2f, body);
            RRect(Rc(cx - u * 0.3f + lx * u * 0.05f, cy - u * 0.05f, u * 0.6f, u * 0.75f), u * 0.28f, body);
            Circ(cx + lx * u * 0.08f, cy - u * 0.42f, u * 0.5f, body); DrawEllipse((int)(cx - u * 0.14f + lx * u * 0.08f), (int)(cy - u * 0.6f), u * 0.17f, u * 0.11f, Rgba(255, 255, 255, (int)(110 * alpha))); break; }
        case CH_ROBO: {
            Ln(cx, cy - u * 0.62f, cx, cy - u * 0.95f, u * 0.09f, dark); Circ(cx, cy - u * 0.98f, u * 0.11f, Alpha(Hx(0xff5a5f), alpha));
            RRect(Rc(cx - u * 0.42f, cy + u * 0.55f, u * 0.3f, u * 0.28f), u * 0.08f, dark); RRect(Rc(cx + u * 0.12f, cy + u * 0.55f, u * 0.3f, u * 0.28f), u * 0.08f, dark);
            RRect(Rc(cx - u * 0.72f, cy - u * 0.62f, u * 1.44f, u * 1.25f), u * 0.3f, Rgba(205, 212, 226, (int)(255 * alpha)));
            RRect(Rc(cx - u * 0.6f, cy - u * 0.4f, u * 1.2f, u * 0.62f), u * 0.2f, black);
            for (int i = -1; i <= 1; i += 2) RRect(Rc(cx + i * u * 0.27f - u * 0.13f + lx * u * 0.06f, cy - u * 0.24f + ly * u * 0.04f, u * 0.26f, u * 0.3f), u * 0.08f, light);
            Circ(cx - u * 0.72f, cy + u * 0.1f, u * 0.1f, body); Circ(cx + u * 0.72f, cy + u * 0.1f, u * 0.1f, body); RRect(Rc(cx - u * 0.72f, cy + u * 0.38f, u * 1.44f, u * 0.2f), u * 0.08f, body); break; }
        case CH_GHOST: {
            Color g = Rgba((int)(Lerpf(245, tint.r, 0.3f)), (int)(Lerpf(248, tint.g, 0.3f)), (int)(Lerpf(255, tint.b, 0.3f)), (int)(235 * alpha)); cy -= u * 0.06f;
            Circ(cx, cy - u * 0.15f, u * 0.68f, g); RRect(Rc(cx - u * 0.68f, cy - u * 0.15f, u * 1.36f, u * 0.75f), u * 0.05f, g);
            for (int i = 0; i < 3; i++) Circ(cx - u * 0.45f + i * u * 0.45f, cy + u * 0.6f + sinf(t * 6 + i) * u * 0.04f, u * 0.23f, g);
            for (int i = -1; i <= 1; i += 2) { DrawEllipse((int)(cx + i * u * 0.27f + lx * u * 0.07f), (int)(cy - u * 0.2f + ly * u * 0.05f), u * 0.13f, u * 0.19f, black); }
            Circ(cx + lx * u * 0.07f, cy + u * 0.18f, u * 0.09f, black); Circ(cx - u * 0.5f, cy + u * 0.02f, u * 0.13f, Alpha(Hx(0xff9ec0), alpha * 0.6f)); Circ(cx + u * 0.5f, cy + u * 0.02f, u * 0.13f, Alpha(Hx(0xff9ec0), alpha * 0.6f)); break; }
        case CH_KITTY: {
            Tri(V2(cx - u * 0.66f, cy - u * 0.2f), V2(cx - u * 0.6f, cy - u * 0.95f), V2(cx - u * 0.12f, cy - u * 0.55f), body); Tri(V2(cx + u * 0.66f, cy - u * 0.2f), V2(cx + u * 0.6f, cy - u * 0.95f), V2(cx + u * 0.12f, cy - u * 0.55f), body);
            Tri(V2(cx - u * 0.52f, cy - u * 0.35f), V2(cx - u * 0.52f, cy - u * 0.8f), V2(cx - u * 0.24f, cy - u * 0.55f), Alpha(Hx(0xffb3c7), alpha)); Tri(V2(cx + u * 0.52f, cy - u * 0.35f), V2(cx + u * 0.52f, cy - u * 0.8f), V2(cx + u * 0.24f, cy - u * 0.55f), Alpha(Hx(0xffb3c7), alpha));
            DrawEllipse((int)cx, (int)(cy + u * 0.08f), u * 0.78f, u * 0.7f, body);
            for (int i = -1; i <= 1; i += 2) { DrawEllipse((int)(cx + i * u * 0.3f + lx * u * 0.06f), (int)(cy - u * 0.05f + ly * u * 0.04f), u * 0.15f, u * 0.2f, Alpha(Hx(0xdff5a0), alpha)); DrawEllipse((int)(cx + i * u * 0.3f + lx * u * 0.08f), (int)(cy - u * 0.05f + ly * u * 0.05f), u * 0.06f, u * 0.17f, black); }
            Tri(V2(cx - u * 0.1f, cy + u * 0.2f), V2(cx + u * 0.1f, cy + u * 0.2f), V2(cx, cy + u * 0.32f), Alpha(Hx(0xff8fae), alpha));
            for (int i = -1; i <= 1; i += 2) { Ln(cx + i * u * 0.35f, cy + u * 0.3f, cx + i * u * 0.95f, cy + u * 0.22f, u * 0.05f, white); Ln(cx + i * u * 0.35f, cy + u * 0.38f, cx + i * u * 0.95f, cy + u * 0.46f, u * 0.05f, white); } break; }
        case CH_KNIGHT: {
            Color steel = Rgba(196, 204, 218, (int)(255 * alpha));
            Tri(V2(cx - u * 0.12f, cy - u * 0.62f), V2(cx + u * 0.28f, cy - u * 0.62f), V2(cx + u * 0.72f, cy - u * 1.12f), body); Tri(V2(cx - u * 0.22f, cy - u * 0.62f), V2(cx + u * 0.05f, cy - u * 0.62f), V2(cx + u * 0.28f, cy - u * 1.05f), light);
            RRect(Rc(cx - u * 0.68f, cy - u * 0.72f, u * 1.36f, u * 1.55f), u * 0.5f, steel);
            RRect(Rc(cx - u * 0.52f, cy - u * 0.3f + ly * u * 0.03f, u * 1.04f, u * 0.34f), u * 0.1f, black);
            for (int i = -1; i <= 1; i += 2) Circ(cx + i * u * 0.24f + lx * u * 0.05f, cy - u * 0.13f, u * 0.07f, Alpha(Hx(0x7df9ff), alpha));
            Ln(cx, cy - u * 0.7f, cx, cy + u * 0.8f, u * 0.08f, Rgba(150, 158, 175, (int)(255 * alpha))); RRect(Rc(cx - u * 0.6f, cy + u * 0.3f, u * 1.2f, u * 0.14f), u * 0.05f, body); break; }
        case CH_ALIEN: {
            Ln(cx - u * 0.3f, cy - u * 0.62f, cx - u * 0.5f, cy - u * 0.98f, u * 0.07f, dark); Circ(cx - u * 0.52f, cy - u * 1.0f, u * 0.1f, light);
            Ln(cx + u * 0.3f, cy - u * 0.62f, cx + u * 0.5f, cy - u * 0.98f, u * 0.07f, dark); Circ(cx + u * 0.52f, cy - u * 1.0f, u * 0.1f, light);
            DrawEllipse((int)cx, (int)(cy + u * 0.62f), u * 0.3f, u * 0.26f, dark);
            DrawEllipse((int)cx, (int)(cy - u * 0.05f), u * 0.82f, u * 0.68f, body);
            for (int i = -1; i <= 1; i += 2) { DrawEllipse((int)(cx + i * u * 0.33f + lx * u * 0.05f), (int)(cy - u * 0.02f + ly * u * 0.04f), u * 0.24f, u * 0.3f, black); Circ(cx + i * u * 0.28f, cy - u * 0.14f, u * 0.07f, white); }
            Arc(cx, cy + u * 0.2f, u * 0.2f, u * 0.27f, 20, 160, dark); break; }
        default: {                                                            /* NINJA */
            Color ink = Rgba(44, 46, 64, (int)(255 * alpha));
            Tri(V2(cx + u * 0.6f, cy - u * 0.28f), V2(cx + u * 1.05f, cy - u * 0.5f - lx * 0.0f), V2(cx + u * 0.85f, cy - u * 0.05f), body); Tri(V2(cx + u * 0.6f, cy - u * 0.2f), V2(cx + u * 1.0f, cy + u * 0.05f), V2(cx + u * 0.8f, cy + u * 0.25f), body);
            Circ(cx, cy, u * 0.78f, ink); RRect(Rc(cx - u * 0.78f, cy - u * 0.3f, u * 1.56f, u * 0.28f), u * 0.05f, body);
            RRect(Rc(cx - u * 0.52f, cy - u * 0.24f + ly * u * 0.02f, u * 1.04f, u * 0.3f), u * 0.12f, Rgba(245, 235, 220, (int)(255 * alpha)));
            for (int i = -1; i <= 1; i += 2) Circ(cx + i * u * 0.24f + lx * u * 0.09f, cy - u * 0.09f + ly * u * 0.04f, u * 0.08f, black); break; }
    }
}

/* ---- tile artwork ---- */
static void DrawSpikesArt(float cx, float cy, float cs, float h) {
    RRect(Rc(cx - cs * 0.32f, cy - cs * 0.32f, cs * 0.64f, cs * 0.64f), cs * 0.1f, Rgba(30, 30, 40, 200));
    if (h > 0 && h < 0.95f) Glow(cx, cy, cs * 0.55f, Rgba(255, 150, 60, 180));
    for (int i = 0; i < 4; i++) {
        float sx = cx + ((i & 1) ? 0.15f : -0.15f) * cs, sy = cy + ((i & 2) ? 0.15f : -0.15f) * cs, hh = cs * (0.06f + 0.26f * h);
        Tri(V2(sx, sy - hh), V2(sx - cs * 0.09f, sy + cs * 0.1f), V2(sx + cs * 0.09f, sy + cs * 0.1f), h >= 0.95f ? Hx(0xe8ecf4) : Hx(0x8a90a0));
        if (h >= 0.95f) Circ(sx, sy - hh, cs * 0.03f, Hx(0xff5a5f));
    }
}
static void DrawExitArt(float cx, float cy, float cs, float t, float decoy, Color accent, Color glow) {
    float pulse = 0.5f + 0.5f * sinf(t * 3.2f);
    Glow(cx, cy, cs * (0.85f + 0.12f * pulse), Alpha(glow, 0.9f));
    Circ(cx, cy, cs * 0.38f, Hx(0x0b1030)); Circ(cx, cy, cs * 0.31f, Hx(0x1d2a6b));
    for (int i = 0; i < 3; i++) Arc(cx, cy, cs * (0.12f + 0.07f * i), cs * (0.16f + 0.07f * i), t * (90 + 40 * i) + i * 60, t * (90 + 40 * i) + i * 60 + 200, Alpha(accent, 0.9f));
    Arc(cx, cy, cs * 0.36f, cs * 0.42f, t * 40, t * 40 + 270, Alpha(glow, 0.95f));
    if (decoy > 0.5f) DrawTC("?", cx, cy + cs * 0.02f, cs * 0.34f, Rgba(255, 255, 255, 240));
    else DrawIcon(IC_STAR, cx, cy, cs * 0.3f, Hx(0xffe066));
}
static void DrawObject(int obj, int arg, float cx, float cy, float cs, float t, float f, Color accent, Color glow) {
    switch (obj) {
        case OB_COIN: { float spin = fabsf(cosf(t * 2.4f + f)) * 0.75f + 0.25f, r = cs * 0.2f, by = cy + sinf(t * 3 + f) * cs * 0.03f;
            DrawEllipse((int)cx, (int)by, r * spin + cs * 0.03f, r + cs * 0.03f, Hx(0xc98a00)); DrawEllipse((int)cx, (int)by, r * spin, r, Hx(0xffd23f));
            DrawEllipse((int)(cx - r * spin * 0.25f), (int)(by - r * 0.3f), r * spin * 0.3f, r * 0.35f, Rgba(255, 255, 255, 130)); break; }
        case OB_CLOCK: { float r = cs * 0.24f; Glow(cx, cy, cs * 0.5f, Rgba(125, 249, 255, 120)); Circ(cx, cy, r, Hx(0x2b8fd6)); Circ(cx, cy, r * 0.8f, Hx(0xf4fbff));
            float a = t * 1.5f; Ln(cx, cy, cx + sinf(a) * r * 0.62f, cy - cosf(a) * r * 0.62f, cs * 0.045f, Hx(0x14406a)); Ln(cx, cy, cx + sinf(a / 12) * r * 0.4f, cy - cosf(a / 12) * r * 0.4f, cs * 0.05f, Hx(0x14406a));
            DrawTC("+10", cx, cy - r - cs * 0.1f, cs * 0.2f, Hx(0x7df9ff)); break; }
        case OB_KEY: { Color k = Hx(KEYC[arg % 3]); float by = cy + sinf(t * 3 + f) * cs * 0.03f; Glow(cx, by, cs * 0.5f, Alpha(k, 0.5f));
            Arc(cx - cs * 0.13f, by, cs * 0.06f, cs * 0.14f, 0, 360, k); Ln(cx - cs * 0.02f, by, cx + cs * 0.24f, by, cs * 0.07f, k); Ln(cx + cs * 0.15f, by, cx + cs * 0.15f, by + cs * 0.11f, cs * 0.06f, k); Ln(cx + cs * 0.24f, by, cx + cs * 0.24f, by + cs * 0.09f, cs * 0.06f, k);
            for (int i = 0; i <= arg % 3; i++) Circ(cx - cs * 0.13f + (i - (arg % 3) / 2.0f) * cs * 0.06f, by - cs * 0.2f, cs * 0.022f, Rgba(255, 255, 255, 230)); break; }
        case OB_SWITCH: { Color k = Hx(SWC[arg % 2]); int on = f > 0.5f; Circ(cx, cy, cs * 0.3f, Rgba(20, 22, 34, 220)); Arc(cx, cy, cs * 0.26f, cs * 0.3f, 0, 360, k);
            if (on) Glow(cx, cy, cs * 0.5f, Alpha(k, 0.7f)); Circ(cx, cy + (on ? cs * 0.03f : 0), cs * (on ? 0.14f : 0.17f), on ? Lighter(k, 0.3f) : Darker(k, 0.35f)); break; }
        case OB_TELE: { Color k = Hx(TELC[arg % 4]); Glow(cx, cy, cs * 0.8f, Alpha(k, 0.8f)); Circ(cx, cy, cs * 0.3f, Alpha(Darker(k, 0.75f), 0.95f));
            Arc(cx, cy, cs * 0.25f, cs * 0.31f, t * 200, t * 200 + 240, k); Arc(cx, cy, cs * 0.15f, cs * 0.2f, -t * 260, -t * 260 + 220, Lighter(k, 0.4f)); Circ(cx, cy, cs * 0.05f, Rgba(255, 255, 255, 230)); break; }
        case OB_SPIKE: DrawSpikesArt(cx, cy, cs, f); break;
        case OB_CHECK: { int act = f > 0.5f; Color k = act ? Hx(0x3ddc84) : Hx(0x9aa0b4); if (act) Glow(cx, cy, cs * 0.6f, Alpha(k, 0.6f));
            Circ(cx - cs * 0.1f, cy + cs * 0.26f, cs * 0.07f, Darker(k, 0.4f)); Ln(cx - cs * 0.1f, cy + cs * 0.26f, cx - cs * 0.1f, cy - cs * 0.3f, cs * 0.05f, Darker(k, 0.3f));
            Tri(V2(cx - cs * 0.08f, cy - cs * 0.3f), V2(cx + cs * 0.3f, cy - cs * 0.16f + sinf(t * 4) * cs * 0.02f), V2(cx - cs * 0.08f, cy - cs * 0.02f), k); break; }
        case OB_CLUE: { float by = cy + sinf(t * 2.5f) * cs * 0.02f; Glow(cx, by, cs * 0.5f, Rgba(255, 217, 160, 110)); RRect(Rc(cx - cs * 0.2f, by - cs * 0.16f, cs * 0.4f, cs * 0.32f), cs * 0.05f, Hx(0xf3dfae));
            Circ(cx - cs * 0.2f, by, cs * 0.06f, Hx(0xc9a464)); Circ(cx + cs * 0.2f, by, cs * 0.06f, Hx(0xc9a464)); for (int i = 0; i < 3; i++) Ln(cx - cs * 0.1f, by - cs * 0.08f + i * cs * 0.08f, cx + cs * 0.1f, by - cs * 0.08f + i * cs * 0.08f, cs * 0.025f, Hx(0x8a6a34)); break; }
        case OB_EXIT: DrawExitArt(cx, cy, cs, t, f, accent, glow); break;
        case OB_FAKE: if (f < 2.0f) DrawExitArt(cx, cy, cs, t * (0.9f + 0.1f * sinf(t * 7)), 1.0f, accent, glow);
            else { for (int i = 0; i < 6; i++) { float a = i * 1.05f; Circ(cx + cosf(a) * cs * 0.18f, cy + sinf(a) * cs * 0.16f, cs * (0.12f + 0.03f * (i & 1)), Hx(i & 1 ? 0x6d7284 : 0x8a90a2)); }
                Ln(cx - cs * 0.2f, cy - cs * 0.2f, cx + cs * 0.2f, cy + cs * 0.2f, cs * 0.06f, Hx(0xff5a5f)); Ln(cx + cs * 0.2f, cy - cs * 0.2f, cx - cs * 0.2f, cy + cs * 0.2f, cs * 0.06f, Hx(0xff5a5f)); } break;
        case OB_START: Arc(cx, cy, cs * 0.28f, cs * 0.33f, 0, 360, Alpha(accent, 0.55f)); Circ(cx, cy, cs * 0.24f, Alpha(accent, 0.14f)); break;
        default: break;
    }
}

/* ---- when the maze is zoomed far out the detailed artwork is just mush, so draw clear simple markers instead ---- */
static void DrawObjectLod(int obj, int arg, float cx, float cy, float cs, float t, float f, Color accent, Color glow) {
    float pul = 0.5f + 0.5f * sinf(t * 4.0f);
    switch (obj) {
        case OB_COIN:  Circ(cx, cy, Maxf(U(1.8f), cs * 0.2f), Hx(0xffd23f)); break;
        case OB_CLOCK: Circ(cx, cy, Maxf(U(2.4f), cs * 0.24f), Hx(0x7df9ff)); break;
        case OB_KEY:   { float rr = Maxf(U(3.0f), cs * 0.26f); Circ(cx, cy, rr + U(1.1f), Rgba(255, 255, 255, 230)); Circ(cx, cy, rr, Hx(KEYC[arg % 3])); break; }
        case OB_SWITCH:{ Color k = Hx(SWC[arg % 2]); float rr = Maxf(U(2.8f), cs * 0.26f); Arc(cx, cy, rr * 0.62f, rr, 0, 360, k); if (f > 0.5f) Circ(cx, cy, rr * 0.45f, k); break; }
        case OB_TELE:  { Color k = Hx(TELC[arg % 4]); float rr = Maxf(U(3.2f), cs * 0.3f); Circ(cx, cy, rr * (1.3f + 0.25f * pul), Alpha(k, 0.35f)); Circ(cx, cy, rr, k); break; }
        case OB_SPIKE: { float rr = Maxf(U(2.4f), cs * 0.26f); Tri(V2(cx, cy - rr), V2(cx - rr, cy + rr * 0.8f), V2(cx + rr, cy + rr * 0.8f), f >= 0.95f ? Hx(0xff5a5f) : Hx(0x6a6f80)); break; }
        case OB_CHECK: Circ(cx, cy, Maxf(U(2.6f), cs * 0.25f), f > 0.5f ? Hx(0x3ddc84) : Hx(0x9aa0b4)); break;
        case OB_CLUE:  { float rr = Maxf(U(2.4f), cs * 0.22f); DrawRectangleRec(Rc(cx - rr, cy - rr * 0.8f, rr * 2, rr * 1.6f), Hx(0xf3dfae)); break; }
        case OB_EXIT: case OB_FAKE: {
            if (obj == OB_FAKE && f >= 2.0f) { Circ(cx, cy, Maxf(U(2.5f), cs * 0.25f), Hx(0x6d7284)); break; }
            float rr = Maxf(U(6.0f), cs * 0.5f); Circ(cx, cy, rr * (1.5f + 0.35f * pul), Alpha(glow, 0.45f)); Circ(cx, cy, rr, Hx(0x1d2a6b));
            if (obj == OB_FAKE || f > 0.5f) DrawTC("?", cx, cy, rr * 1.35f, WHITE); else DrawIcon(IC_STAR, cx, cy, rr * 1.5f, Hx(0xffe066));
            break; }
        case OB_START: Circ(cx, cy, Maxf(U(2.5f), cs * 0.28f), Alpha(accent, 0.5f)); break;
        default: break;
    }
}

/* ---- the maze view: where cells are on screen ---- */
typedef struct { Rectangle vp; float cs, ox, oy, shx, shy, wt; int c0, c1, r0, r1; float csDef, zMin, zMax; } View;
static View g_v;
static int g_pinch;                  /* 1 while two fingers are zooming the maze */

/* zoom limits for this screen: csDef = normal cell size in pixels, zMin = whole maze visible, zMax = very close */
static void ZoomMetrics(const Run *r, Rectangle vp, float *csDef, float *zMin, float *zMax) {
    const Maze *m = &r->mz;
    float fit = Maxf(1.0f, Minf(vp.width / m->w, vp.height / m->h)), minCell = U(22), maxCell = U(46);
    float cd = (fit >= U(16)) ? Minf(fit, maxCell) : minCell, csMax = Maxf(U(96), cd * 1.8f);
    *csDef = cd; *zMin = Minf(1.0f, 0.96f * fit / cd); *zMax = csMax / cd;
}

static void ViewSetup(Run *r, Rectangle vp, float dt) {
    View *v = &g_v; const Maze *m = &r->mz; v->vp = vp;
    float csDef, zMin, zMax; ZoomMetrics(r, vp, &csDef, &zMin, &zMax); v->csDef = csDef; v->zMin = zMin; v->zMax = zMax;
    float zt = r->overview ? zMin : Clampf(r->zoom, zMin, zMax);          /* MAP button = zoom all the way out */
    if (!r->overview) r->zoom = zt;
    if (r->zoomCur <= 0.01f) r->zoomCur = zt;
    if (g_pinch || dt <= 0) r->zoomCur = zt; else r->zoomCur += (zt - r->zoomCur) * (1 - expf(-dt * 10.0f));
    v->cs = csDef * r->zoomCur;
    float halfW = vp.width / 2 / v->cs, halfH = vp.height / 2 / v->cs, tr, tc;
    if (r->overview) { tc = m->w / 2.0f; tr = m->h / 2.0f; }
    else if (r->freeLook) { tc = r->lookC; tr = r->lookR; }                /* parked where the player looked */
    else { tc = r->vc + 0.5f; tr = r->vr + 0.5f; }                         /* following the runner */
    tc = (m->w <= halfW * 2 + 0.01f) ? m->w / 2.0f : Clampf(tc, halfW - 0.3f, m->w - halfW + 0.3f);
    tr = (m->h <= halfH * 2 + 0.01f) ? m->h / 2.0f : Clampf(tr, halfH - 0.3f, m->h - halfH + 0.3f);
    if (r->freeLook && !r->overview) { r->lookC = tc; r->lookR = tr; }     /* never park outside the maze */
    float k = g_pinch ? 1.0f : 1 - expf(-dt * 9.0f); r->camC += (tc - r->camC) * k; r->camR += (tr - r->camR) * k;
    if (dt <= 0) { r->camC = tc; r->camR = tr; }
    float sa = g_shake * g_S;
    v->shx = sa > 0.01f ? Rf(-sa, sa) : 0; v->shy = sa > 0.01f ? Rf(-sa, sa) : 0;
    v->ox = vp.x + vp.width / 2 - r->camC * v->cs + v->shx; v->oy = vp.y + vp.height / 2 - r->camR * v->cs + v->shy;
    v->wt = Maxf(1.6f, v->cs * 0.21f);
    v->c0 = Maxi(0, (int)floorf((vp.x - v->ox) / v->cs)); v->c1 = Mini(m->w - 1, (int)floorf((vp.x + vp.width - v->ox) / v->cs));
    v->r0 = Maxi(0, (int)floorf((vp.y - v->oy) / v->cs)); v->r1 = Mini(m->h - 1, (int)floorf((vp.y + vp.height - v->oy) / v->cs));
}
static float CX(float c) { return g_v.ox + c * g_v.cs; }
static float CY(float r) { return g_v.oy + r * g_v.cs; }

/* jump back to the runner at normal size */
static void ZoomLocate(Run *r) { r->overview = 0; r->freeLook = 0; r->zoom = 1.0f; r->lastMapTapT = -10; }
/* + / - buttons (and keys): zoom around the middle of the view */
static void ZoomStep(Run *r, float factor) {
    if (r->overview) { r->overview = 0; r->freeLook = 1; r->lookC = r->camC; r->lookR = r->camR; r->zoom = r->zoomCur; }
    r->zoom = Clampf(r->zoomCur * factor, g_v.zMin, g_v.zMax);
}

/* fog of war: 0 = never seen, 1 = remembered, 2 = in view (with fade near the edge) */
static float FogVis(const Run *r, int rr, int cc, int *hidden) {
    *hidden = 0; if (!r->fog && !r->overview) return 1.0f;
    float R = r->spec.fogRadius > 0 ? (float)r->spec.fogRadius : 5.0f, d = sqrtf(Sq(rr - r->vr) + Sq(cc - r->vc));
    if (r->overview) { if (!r->seen[rr][cc] && r->fog) { *hidden = 1; return 0; } return r->fog ? 0.6f : 1.0f; }
    if (d <= R) return Clampf((R - d) / 1.6f, 0, 1) * 0.0f + (d < R - 1.6f ? 1.0f : Clampf((R - d) / 1.6f, 0, 1) * 0.5f + 0.5f);
    if (r->seen[rr][cc]) return 0.45f;
    *hidden = 1; return 0;
}

static void DrawWorld(Run *r, const Theme *T) {
    View *v = &g_v; const Maze *m = &r->mz; float cs = v->cs, wt = v->wt, t = g_t; int lod = cs < U(15), deco = cs >= U(20);   /* lod = zoomed far out: skip fine detail */
    BeginScissorMode((int)v->vp.x, (int)v->vp.y, (int)v->vp.width, (int)v->vp.height);
    DrawRectangleRec(v->vp, Darker(T->floorA, 0.6f));
    /* 1. floors */
    for (int rr = v->r0; rr <= v->r1; rr++) for (int cc = v->c0; cc <= v->c1; cc++) {
        int hid; FogVis(r, rr, cc, &hid); if (hid) continue;
        float x = CX((float)cc), y = CY((float)rr); const Cell *cl = &m->cell[rr][cc];
        DrawRectangleRec(Rc(x, y, cs + 1, cs + 1), ((rr + cc) & 1) ? T->floorA : T->floorB);
        uint32_t h = Hash2(rr, cc);
        if (deco && (h & 7) == 0) Circ(x + cs * (0.2f + (h >> 8 & 63) / 100.0f), y + cs * (0.2f + (h >> 14 & 63) / 100.0f), cs * 0.05f, Alpha(Darker(T->floorA, 0.4f), 0.35f));
        if (deco && ((h >> 4) & 15) == 1) Ln(x + cs * 0.3f, y + cs * 0.65f, x + cs * 0.55f, y + cs * 0.55f, Maxf(1, cs * 0.03f), Alpha(Darker(T->floorA, 0.4f), 0.3f));
        if (cl->floor == FL_ICE) {
            DrawRectangleRec(Rc(x, y, cs + 1, cs + 1), Rgba(150, 220, 255, 120));
            if (deco) { Ln(x + cs * 0.2f, y + cs * 0.4f, x + cs * 0.45f, y + cs * 0.15f, Maxf(1, cs * 0.05f), Rgba(255, 255, 255, 170)); Ln(x + cs * 0.5f, y + cs * 0.85f, x + cs * 0.85f, y + cs * 0.5f, Maxf(1, cs * 0.05f), Rgba(255, 255, 255, 130)); }
        }
    }
    /* 2. objects under the walls */
    int decoyMode = m->nfake > 0;
    for (int rr = v->r0; rr <= v->r1; rr++) for (int cc = v->c0; cc <= v->c1; cc++) {
        int hid; float vis = FogVis(r, rr, cc, &hid); if (hid) continue;
        const Cell *cl = &m->cell[rr][cc]; if (cl->obj == OB_NONE) continue;
        float cx = CX(cc + 0.5f), cy = CY(rr + 0.5f), f = 0; int obj = cl->obj;
        if ((obj == OB_COIN || obj == OB_CLOCK || obj == OB_CLUE) && r->taken[rr][cc]) continue;
        if (obj == OB_COIN || obj == OB_KEY || obj == OB_CLOCK) f = (float)(Hash2(rr, cc) % 628) / 100.0f;
        if (obj == OB_SWITCH) f = (r->ps.sw >> cl->arg) & 1;
        if (obj == OB_SPIKE) f = SpikeH(r->gclock, rr, cc);
        if (obj == OB_CHECK) f = r->taken[rr][cc];
        if (obj == OB_EXIT) f = decoyMode;
        if (obj == OB_FAKE) f = r->sealed[rr][cc] ? 2.0f : 1.0f;
        if (obj == OB_KEY && (r->ps.keys >> cl->arg & 1)) continue;
        (void)vis; if (lod) DrawObjectLod(obj, cl->arg, cx, cy, cs, t, f, T->accent, T->glow); else DrawObject(obj, cl->arg, cx, cy, cs, t, f, T->accent, T->glow);
    }
    /* 3. walls: shadow, body, top light (three passes so shadows never paint over walls) */
    for (int pass = 0; pass < 3; pass++) if (lod && pass != 1) continue; else
        for (int rr = v->r0; rr <= v->r1 + 1 && rr <= m->h; rr++) for (int cc = v->c0; cc <= v->c1 + 1 && cc <= m->w; cc++) {
            for (int k = 0; k < 2; k++) {
                int horiz = (k == 0);       /* horizontal edge above cell (rr,cc) / vertical edge left of cell (rr,cc) */
                int a_r = rr, a_c = cc, b_r = horiz ? rr - 1 : rr, b_c = horiz ? cc : cc - 1; int wall;
                if (horiz && cc > v->c1) continue; if (!horiz && rr > v->r1) continue;
                int inA = a_r < m->h && a_c < m->w, inB = b_r >= 0 && b_c >= 0;
                if (inA && inB) wall = m->cell[a_r][a_c].e[horiz ? DIR_UP : DIR_LEFT] == E_WALL; else wall = 1;
                if (!wall) continue;
                int hidA = 1, hidB = 1, hh;
                if (inA) { FogVis(r, a_r, a_c, &hh); hidA = hh; } if (inB) { FogVis(r, b_r, b_c, &hh); hidB = hh; }
                if (hidA && hidB) continue;
                float x = CX((float)cc), y = CY((float)rr), x1 = horiz ? x + cs : x, y1 = horiz ? y : y + cs;
                float ex = wt * 0.5f; Rectangle w = horiz ? Rc(x - ex, y - wt / 2, cs + wt, wt) : Rc(x - wt / 2, y - ex, wt, cs + wt);
                (void)x1; (void)y1;
                if (pass == 0) DrawRectangleRec(Rc(w.x + wt * 0.28f, w.y + wt * 0.5f, w.width, w.height), Rgba(0, 0, 0, 95));
                else if (pass == 1) DrawRectangleRec(w, T->wall);
                else DrawRectangleRec(horiz ? Rc(w.x, w.y, w.width, wt * 0.42f) : Rc(w.x, w.y, wt * 0.42f, w.height), T->wallHi);
            }
        }
    /* 4. special edges: doors, gates, moving walls, one-way arrows */
    for (int rr = v->r0; rr <= v->r1; rr++) for (int cc = v->c0; cc <= v->c1; cc++) {
        int hid; FogVis(r, rr, cc, &hid); if (hid) continue;
        const Cell *cl = &m->cell[rr][cc];
        for (int d = 0; d < 4; d++) {
            int e = cl->e[d], nr = rr + DR[d], nc = cc + DC[d]; if (!InB(m, nr, nc)) continue;
            float mx = CX(cc + 0.5f + DC[d] * 0.5f), my = CY(rr + 0.5f + DR[d] * 0.5f); int horiz = (d == DIR_UP || d == DIR_DOWN);
            float len = cs * 0.92f; Rectangle bar = horiz ? Rc(mx - len / 2, my - wt * 0.7f, len, wt * 1.4f) : Rc(mx - wt * 0.7f, my - len / 2, wt * 1.4f, len);
            if (e == E_ONEWAY) {
                float a = cs * 0.2f; Color ac = Alpha(T->accent, 0.95f);
                Vector2 tip = V2(mx + DC[d] * a, my + DR[d] * a), b1 = V2(mx - DC[d] * a * 0.4f + DR[d] * a * 0.9f, my - DR[d] * a * 0.4f + DC[d] * a * 0.9f), b2 = V2(mx - DC[d] * a * 0.4f - DR[d] * a * 0.9f, my - DR[d] * a * 0.4f - DC[d] * a * 0.9f);
                Glow(mx, my, cs * 0.35f, Alpha(T->accent, 0.35f)); Tri(tip, b1, b2, ac); continue;
            }
            if (d != DIR_DOWN && d != DIR_RIGHT) continue;
            if (e == E_DOOR) {
                Color k = Hx(KEYC[cl->ea[d] % 3]); int open = (r->ps.keys >> cl->ea[d]) & 1;
                if (open) { for (int i = 0; i < 6; i++) { float q = (i + 0.5f) / 6; Circ(horiz ? mx - len / 2 + q * len : mx, horiz ? my : my - len / 2 + q * len, wt * 0.24f, Alpha(k, 0.75f)); } }
                else { RRect(bar, wt * 0.3f, Darker(k, 0.35f)); RRect(Rc(bar.x + wt * 0.15f, bar.y + wt * 0.15f, bar.width - wt * 0.3f, bar.height - wt * 0.3f), wt * 0.25f, k); DrawIcon(IC_LOCK, mx, my, Minf(cs * 0.36f, wt * 3.2f), Rgba(255, 255, 255, 235)); }
            } else if (e == E_GATE_ON || e == E_GATE_OFF) {
                Color k = Hx(SWC[cl->ea[d] % 2]); int on = (r->ps.sw >> cl->ea[d]) & 1, closed = (e == E_GATE_ON) ? !on : on;
                if (closed) { RRect(bar, wt * 0.3f, Darker(k, 0.4f)); int n = (int)(len / (wt * 1.1f)); for (int i = 0; i < n; i++) { float p = (i + 0.5f) / n; if (horiz) DrawRectangleRec(Rc(bar.x + p * len - wt * 0.22f, bar.y + wt * 0.08f, wt * 0.44f, wt * 1.24f), k); else DrawRectangleRec(Rc(bar.x + wt * 0.08f, bar.y + p * len - wt * 0.22f, wt * 1.24f, wt * 0.44f), k); } }
                else { for (int i = 0; i < 6; i++) { float p = (i + 0.5f) / 6; Circ(horiz ? bar.x + p * len : mx, horiz ? my : bar.y + p * len, wt * 0.24f, Alpha(k, 0.55f)); } }
            } else if (e == E_MOVER) {
                int open = MoverOpenAt(r->gclock, cl->ea[d]); float warn = MoverClosingSoon(r->gclock, cl->ea[d]) * (sinf(t * 30) > 0 ? 1.0f : 0.25f);
                if (!open) { RRect(bar, wt * 0.3f, Hx(0x3a2a10)); int n = (int)(len / (wt * 1.2f)); for (int i = 0; i < n; i++) { float p = (i + 0.5f) / n; Color hz = (i & 1) ? Hx(0xffc21f) : Hx(0x2a1f10); if (horiz) DrawRectangleRec(Rc(bar.x + p * len - wt * 0.3f, bar.y + wt * 0.1f, wt * 0.6f, wt * 1.2f), hz); else DrawRectangleRec(Rc(bar.x + wt * 0.1f, bar.y + p * len - wt * 0.3f, wt * 1.2f, wt * 0.6f), hz); } }
                else { for (int i = 0; i < 6; i++) { float p = (i + 0.5f) / 6; Circ(horiz ? bar.x + p * len : mx, horiz ? my : bar.y + p * len, wt * 0.22f, Alpha(Hx(0xffc21f), 0.4f + 0.5f * warn)); } }
            }
        }
    }
    EndScissorMode();
}

static void DrawHintPath(const Run *r) {
    if (!r->hintOn || r->hint.n < 2) return;
    float cs = g_v.cs, ph = fmodf(g_t * 1.6f, 1.0f); Color c = Hx(0xffe066);
    BeginScissorMode((int)g_v.vp.x, (int)g_v.vp.y, (int)g_v.vp.width, (int)g_v.vp.height);
    for (int i = 0; i + 1 < r->hint.n; i++) {
        float ar = r->hint.r[i], ac = r->hint.c[i], br = r->hint.r[i + 1], bc = r->hint.c[i + 1];
        int tele = (ar != br && ac != bc);
        if (tele) { Circ(CX(ac + 0.5f), CY(ar + 0.5f), cs * 0.2f, Alpha(c, 0.7f)); Circ(CX(bc + 0.5f), CY(br + 0.5f), cs * 0.2f, Alpha(c, 0.7f)); continue; }
        float len = fabsf(br - ar) + fabsf(bc - ac);
        for (float s = ph; s < len; s += 1.0f / 1.6f * 0.5f + 0.0f) {
            float k = s / len; Circ(CX(Lerpf(ac, bc, k) + 0.5f), CY(Lerpf(ar, br, k) + 0.5f), cs * 0.07f, Alpha(c, 0.9f));
            if (s > ph + 6) break;
        }
        for (float s = 0; s < len; s += 0.5f) { float k = (s + ph * 0.5f) / len; if (k > 1) break; Circ(CX(Lerpf(ac, bc, k) + 0.5f), CY(Lerpf(ar, br, k) + 0.5f), cs * 0.065f, Alpha(c, 0.85f)); }
    }
    EndScissorMode();
}

static void DrawPlayerWorld(const Run *r, Color tint) {
    float cs = g_v.cs; float cx = CX(r->vc + 0.5f), cy = CY(r->vr + 0.5f), sc = 1.0f, run = 0;
    if (r->nseg > r->shead) { const Seg *s = &r->seg[r->shead]; float u = s->dur > 0 ? r->segT / s->dur : 0; run = 1; if (s->jump) sc = fabsf(cosf(u * WW_PI)); else sc = 1.0f + 0.06f * sinf(u * WW_PI); }
    if (r->nudgeT > 0) { float k = r->nudgeT / 0.12f * cs * 0.12f; cx += DC[r->nudgeDir] * k; cy += DR[r->nudgeDir] * k; }
    BeginScissorMode((int)g_v.vp.x, (int)g_v.vp.y, (int)g_v.vp.width, (int)g_v.vp.height);
    float csz = cs * 0.72f, tt = Clampf((U(17) - cs) / U(6), 0, 1);
    if (tt > 0) {                                       /* zoomed far out: bigger runner + a pulsing ring so he is easy to find */
        float pulse = 0.5f + 0.5f * sinf(g_t * 5.0f), pr = Maxf(U(11), cs * 0.95f) * (1.0f + 0.22f * pulse);
        csz = Lerpf(csz, Maxf(csz, U(15)), tt);
        Glow(cx, cy, pr * 1.7f, Alpha(tint, 0.55f * tt));
        Arc(cx, cy, pr, pr + U(2.4f), 0, 360, Alpha(tint, 0.95f * tt)); Arc(cx, cy, pr + U(2.4f), pr + U(3.8f), 0, 360, Rgba(255, 255, 255, (int)(215 * tt)));
    }
    Glow(cx, cy, cs * 0.8f, Rgba(255, 255, 255, 34));
    DrawCharacter(g_save.selChar, tint, cx, cy, csz * sc, r->facing, g_t, run, 1.0f);
    EndScissorMode();
}

static void DrawFogOverlay(const Run *r, const Theme *T) {
    if (!r->fog && !r->overview) return;
    View *v = &g_v; BeginScissorMode((int)v->vp.x, (int)v->vp.y, (int)v->vp.width, (int)v->vp.height);
    Color base = Darker(T->bgA, 0.4f);
    for (int rr = v->r0; rr <= v->r1; rr++) for (int cc = v->c0; cc <= v->c1; cc++) {
        int hid; float vis = FogVis(r, rr, cc, &hid); float a = hid ? 0.985f : (1.0f - vis) * 0.72f;
        if (a > 0.01f) DrawRectangleRec(Rc(CX((float)cc), CY((float)rr), v->cs + 1, v->cs + 1), Alpha(base, a));
    }
    EndScissorMode();
}

static void DrawWorldFx(const Run *r) {
    float cs = g_v.cs;
    BeginScissorMode((int)g_v.vp.x, (int)g_v.vp.y, (int)g_v.vp.width, (int)g_v.vp.height);
    for (int i = 0; i < g_np; i++) {
        const Particle *p = &g_p[i]; if (p->space != 0) continue; float k = p->life / p->max, x = CX(p->x), y = CY(p->y), sz = p->size * cs; Color c = Alpha(p->c, Clampf(k * 1.6f, 0, 1));
        switch (p->kind) {
            case PK_RING: Arc(x, y, cs * p->size * (1 - k) * 0.9f, cs * p->size * (1 - k) * 0.9f + Maxf(2, cs * 0.05f), 0, 360, c); break;
            case PK_SPARK: Ln(x, y, x - p->vx * cs * 0.06f, y - p->vy * cs * 0.06f, Maxf(2, sz * 0.5f), c); break;
            case PK_STAR: DrawIcon(IC_STAR, x, y, sz * 2.6f * k + 2, c); break;
            default: Circ(x, y, Maxf(1.5f, sz * (0.4f + 0.6f * k)), c); break;
        }
    }
    for (int i = 0; i < g_nft; i++) {
        const FText *f = &g_ft[i]; if (f->space != 0) continue; float k = f->life / f->max, x = CX(f->x), y = CY(f->y) - (1 - k) * cs * 0.9f - cs * 0.2f; float sz = Maxf(U(12), cs * 0.36f);
        DrawTCS(f->s, x, y, sz * (0.85f + 0.3f * EaseOutBack((1 - k) * 4)), Alpha(f->c, Clampf(k * 2.2f, 0, 1)));
    }
    EndScissorMode(); (void)r;
}

/* ---- background + ambient particles (per theme) ---- */
typedef struct { float x, y, vx, vy, s, ph; } Amb;
static Amb g_amb[48]; static int g_ambInit, g_ambTheme = -1;
static void AmbReset(int theme) {
    (void)theme; g_ambTheme = theme;
    for (int i = 0; i < 48; i++) { g_amb[i].x = Rf(0, 1); g_amb[i].y = Rf(0, 1); g_amb[i].s = Rf(0.5f, 1.4f); g_amb[i].ph = Rf(0, 6.28f); g_amb[i].vx = Rf(-0.02f, 0.02f); g_amb[i].vy = Rf(0.02f, 0.06f); }
    g_ambInit = 1;
}
static void AmbUpdate(float dt, int theme) {
    if (!g_ambInit || g_ambTheme != theme) AmbReset(theme);
    int k = THEMES[theme].amb;
    for (int i = 0; i < 48; i++) {
        Amb *a = &g_amb[i]; float sp = 1.0f;
        switch (k) {
            case AMB_LEAVES: a->x += (0.02f * sinf(g_t * 1.2f + a->ph)) * dt; a->y += 0.05f * a->s * dt * sp; break;
            case AMB_SNOW: a->x += 0.015f * sinf(g_t + a->ph) * dt; a->y += 0.04f * a->s * dt; break;
            case AMB_EMBERS: case AMB_SPARKS: a->y -= 0.06f * a->s * dt; a->x += 0.01f * sinf(g_t * 2 + a->ph) * dt; break;
            case AMB_SAND: a->x += 0.12f * a->s * dt; a->y += 0.01f * sinf(g_t + a->ph) * dt; break;
            case AMB_DUST: a->y -= 0.015f * a->s * dt; a->x += 0.01f * sinf(g_t * 0.7f + a->ph) * dt; break;
            default: a->x += a->vx * 0.4f * dt; a->y += a->vy * 0.3f * dt * (i & 1 ? 1 : -1); break;
        }
        if (a->x < -0.05f) a->x += 1.1f; if (a->x > 1.05f) a->x -= 1.1f; if (a->y < -0.05f) a->y += 1.1f; if (a->y > 1.05f) a->y -= 1.1f;
    }
}
static void DrawAmbient(int theme, float alphaMul) {
    const Theme *T = &THEMES[theme]; float S = g_S;
    for (int i = 0; i < 48; i++) {
        const Amb *a = &g_amb[i]; float x = a->x * g_W, y = a->y * g_H, tw = 0.5f + 0.5f * sinf(g_t * 2.2f + a->ph);
        switch (T->amb) {
            case AMB_LEAVES: { Color c = (i % 3 == 0) ? Hx(0xffd75e) : (i % 3 == 1 ? Hx(0x9be564) : Hx(0xff9f43)); DrawEllipse((int)x, (int)y, 4.5f * S * a->s, 2.4f * S * a->s, Alpha(c, 0.55f * alphaMul)); break; }
            case AMB_SNOW: Circ(x, y, 2.2f * S * a->s, Alpha(Hx(0xffffff), 0.7f * alphaMul)); break;
            case AMB_EMBERS: Circ(x, y, 1.8f * S * a->s, Alpha(i & 1 ? Hx(0xffb02e) : Hx(0xff5a1f), (0.3f + 0.6f * tw) * alphaMul)); break;
            case AMB_SPARKS: DrawRectangleRec(Rc(x, y, 3 * S * a->s, 3 * S * a->s), Alpha(i & 1 ? Hx(0x00f0ff) : Hx(0xff2fd0), (0.25f + 0.6f * tw) * alphaMul)); break;
            case AMB_STARS: Circ(x, y, 1.3f * S * a->s * (0.6f + tw), Alpha(Hx(0xffffff), (0.25f + 0.65f * tw) * alphaMul)); break;
            case AMB_SAND: Circ(x, y, 1.4f * S * a->s, Alpha(Hx(0xffe6a3), 0.4f * alphaMul)); break;
            case AMB_DUST: Circ(x, y, 1.6f * S * a->s, Alpha(Hx(0xffe9a0), (0.15f + 0.4f * tw) * alphaMul)); break;
            default: Circ(x, y, 1.5f * S * a->s, Alpha(Hx(0xb8c0d8), (0.1f + 0.25f * tw) * alphaMul)); break;
        }
    }
}
static void DrawBackground(int theme) {
    const Theme *T = &THEMES[theme];
    DrawRectangleGradientV(0, 0, g_W, g_H, T->bgA, T->bgB);
    for (int i = 0; i < 3; i++) {                                                 /* slow drifting colour blobs */
        float x = g_W * (0.5f + 0.4f * sinf(g_t * 0.11f + i * 2.1f)), y = g_H * (0.3f + 0.25f * i + 0.05f * cosf(g_t * 0.17f + i));
        Glow(x, y, Maxf(g_W, g_H) * 0.5f, Alpha(i == 1 ? T->glow : T->accent, 0.35f));
    }
}

/* =====================================================================
   === 12. UI TOOLKIT  (an "immediate mode" UI: every frame we draw the
                          widgets, and a widget returns 1 when it was tapped)
   ===================================================================== */

#if WW_ANDROID || defined(WW_TEST_TOUCH)
  #define WW_USE_TOUCH 1          /* real multi-touch (needed for D-pad + buttons at the same time) */
#else
  #define WW_USE_TOUCH 0          /* desktop: the mouse acts as one finger */
#endif

typedef struct { float x, y; int down, pressed, released; } Ptr;
static Ptr g_ptr;                                   /* the primary finger / mouse */
static int g_uiHot = -1, g_uiId, g_uiOn = 1, g_dragging;
static Rectangle g_uiClip;
static float g_inputLock;

typedef enum { SC_MENU, SC_DIFF, SC_GAME, SC_SHOP, SC_RECORDS, SC_TROPHY, SC_SETTINGS, SC_INFO, SC_LOADING } Scr;
static Scr g_scr = SC_MENU, g_scrNext = SC_MENU, g_infoBack = SC_MENU;
static int g_navPending, g_fadePhase; static float g_fade;
static Mode g_modeSel = M_CLASSIC;
static int g_dlg;                                    /* open dialog: 0 none, 1 reset progress, 2 hint needs coins */

static void Go(Scr s) { if (g_navPending) return; g_scrNext = s; g_navPending = 1; g_fadePhase = 1; g_fade = 0; g_inputLock = 0.25f; }

static void UiBegin(void) {
    Vector2 m = GetMousePosition();
    g_ptr.x = m.x; g_ptr.y = m.y; g_ptr.down = IsMouseButtonDown(MOUSE_BUTTON_LEFT);
    g_ptr.pressed = IsMouseButtonPressed(MOUSE_BUTTON_LEFT); g_ptr.released = IsMouseButtonReleased(MOUSE_BUTTON_LEFT);
    g_uiId = 0; g_uiClip = Rc(0, 0, (float)g_W, (float)g_H); g_uiOn = 1;
    if (g_inputLock > 0) g_inputLock -= g_dt;
}
static void UiEnd(void) { if (!g_ptr.down) { g_uiHot = -1; g_dragging = 0; } }

/* hit-test + press/release tracking for any rectangle */
static int BtnRaw(Rectangle r, int *isDown) {
    int id = ++g_uiId; Vector2 p = V2(g_ptr.x, g_ptr.y);
    int inside = CheckCollisionPointRec(p, r) && CheckCollisionPointRec(p, g_uiClip), on = g_uiOn && g_inputLock <= 0;
    if (on && g_ptr.pressed && inside) g_uiHot = id;
    *isDown = on && g_uiHot == id && g_ptr.down && inside && !g_dragging;
    return on && g_uiHot == id && g_ptr.released && inside && !g_dragging;
}
static void BtnBody(Rectangle r, Color fill, int down, float radius) {
    float d = down ? U(1.5f) : U(4), oy = down ? U(2.5f) : 0, h = r.height - U(4);
    RRect(Rc(r.x, r.y + d, r.width, h), radius, Darker(fill, 0.45f));
    RRect(Rc(r.x, r.y + oy, r.width, h), radius, fill);
    RRect(Rc(r.x + U(3), r.y + oy + U(2), r.width - U(6), h * 0.42f), radius * 0.8f, Rgba(255, 255, 255, 34));
}
static int BtnEx(Rectangle r, const char *label, int icon, Color fill, float fs, int disabled) {
    int down, click = BtnRaw(r, &down);
    if (disabled) { click = 0; down = 0; fill = Hx(0x5b6376); }
    BtnBody(r, fill, down, Minf(U(14), r.height * 0.3f));
    float oy = down ? U(2.5f) : 0, cx = r.x + r.width / 2, cy = r.y + oy + (r.height - U(4)) / 2;
    Color tc = disabled ? Rgba(220, 224, 235, 170) : WHITE;
    if (icon != IC_NONE && label[0]) { float iw = fs * 1.15f, tot = iw + U(7) + TextW(label, fs), x0 = cx - tot / 2; DrawIcon(icon, x0 + iw / 2, cy, iw, tc); DrawTLS(label, x0 + iw + U(7), cy, fs, tc); }
    else if (icon != IC_NONE) DrawIcon(icon, cx, cy, fs * 1.4f, tc);
    else DrawTCS(label, cx, cy, fs, tc);
    if (click) Sfx(SFX_CLICK);
    return click;
}
static int Btn(Rectangle r, const char *label, int icon, Color fill, float fs) { return BtnEx(r, label, icon, fill, fs, 0); }
static int RBtn(float cx, float cy, float rad, int icon, Color fill, float isz) {
    int down, click = BtnRaw(Rc(cx - rad, cy - rad, rad * 2, rad * 2), &down); float oy = down ? U(2) : 0;
    Circ(cx, cy + U(3.5f), rad, Darker(fill, 0.45f)); Circ(cx, cy + oy, rad, fill); Circ(cx, cy + oy - rad * 0.3f, rad * 0.58f, Rgba(255, 255, 255, 30));
    DrawIcon(icon, cx, cy + oy, isz, WHITE);
    if (click) Sfx(SFX_CLICK);
    return click;
}
static int Toggle(Rectangle r, int on) {
    int down, click = BtnRaw(r, &down);
    RRect(r, r.height / 2, on ? Hx(0x2ecc71) : Hx(0x4b5468));
    Circ(on ? r.x + r.width - r.height / 2 : r.x + r.height / 2, r.y + r.height / 2, r.height * 0.4f, WHITE);
    if (click) Sfx(SFX_CLICK);
    return click;
}
static int SegCtl(Rectangle r, const char **labels, int n, int sel) {      /* returns the tapped index or -1 */
    int res = -1; float w = r.width / n;
    RRect(r, r.height * 0.3f, Rgba(8, 12, 28, 170));
    for (int i = 0; i < n; i++) {
        Rectangle b = Rc(r.x + i * w + U(2), r.y + U(2), w - U(4), r.height - U(4)); int down, click = BtnRaw(b, &down);
        if (i == sel) RRect(b, b.height * 0.3f, Hx(0x3b82f6)); else if (down) RRect(b, b.height * 0.3f, Rgba(255, 255, 255, 30));
        DrawTC(labels[i], b.x + b.width / 2, b.y + b.height / 2, b.height * 0.4f, i == sel ? WHITE : Rgba(210, 218, 235, 210));
        if (click) { res = i; Sfx(SFX_CLICK); }
    }
    return res;
}
static void Card(Rectangle r) { RRect(r, U(16), Rgba(8, 12, 28, 165)); RRect(Rc(r.x + U(10), r.y + U(1.5f), r.width - U(20), U(2)), U(1), Rgba(255, 255, 255, 36)); }

typedef struct { float off, vel, startY, startOff, lastY; int active; } Scroll;
static void ScrollBegin(Scroll *s, Rectangle v, float contentH) {
    float maxOff = Maxf(0, contentH - v.height); int inside = CheckCollisionPointRec(V2(g_ptr.x, g_ptr.y), v);
    if (g_uiOn && g_inputLock <= 0) {
        if (g_ptr.pressed && inside) { s->active = 1; s->startY = g_ptr.y; s->startOff = s->off; s->lastY = g_ptr.y; s->vel = 0; }
        if (s->active && g_ptr.down) {
            float dy = g_ptr.y - s->startY; if (fabsf(dy) > U(9)) g_dragging = 1;
            if (g_dragging) { s->off = s->startOff - dy; s->vel = -(g_ptr.y - s->lastY) / Maxf(g_dt, 0.001f); }
            s->lastY = g_ptr.y;
        }
        if (s->active && !g_ptr.down) s->active = 0;
        if (inside) { float w = GetMouseWheelMove(); if (w != 0) { s->off -= w * U(50); s->vel = 0; } }
    }
    if (!s->active) { s->off += s->vel * g_dt; s->vel *= expf(-g_dt * 4.5f); if (fabsf(s->vel) < 5) s->vel = 0; }
    s->off = Clampf(s->off, 0, maxOff);
    BeginScissorMode((int)v.x, (int)v.y, (int)v.width, (int)v.height); g_uiClip = v;
}
static void ScrollEnd(Scroll *s, Rectangle v, float contentH) {
    EndScissorMode(); g_uiClip = Rc(0, 0, (float)g_W, (float)g_H);
    if (contentH > v.height + 1) { float bh = v.height * v.height / contentH, by = v.y + (v.height - bh) * (s->off / (contentH - v.height)); RRect(Rc(v.x + v.width - U(4), by, U(3), bh), U(1.5f), Rgba(255, 255, 255, 80)); }
}

static float AreaBottom(void) { return g_H - g_bannerH - g_safeB; }
static void CoinChip(float rx, float cy) {
    char b[24]; snprintf(b, 24, "%d", g_save.coins); float fs = U(15), w = TextW(b, fs) + U(42);
    RRect(Rc(rx - w, cy - U(15), w, U(30)), U(15), Rgba(8, 12, 28, 175)); DrawIcon(IC_COIN, rx - w + U(17), cy, U(21), Hx(0xffd23f)); DrawTL(b, rx - w + U(32), cy, fs, WHITE);
}
static float Header(const char *title, Scr back) {
    float y = g_safeT + U(4), h = U(48);
    if (RBtn(U(30), y + h / 2, U(19), IC_BACK, Hx(0x3b4460), U(20))) Go(back);
    DrawTCS(title, g_W / 2.0f, y + h / 2, U(21), WHITE); CoinChip(g_W - U(10), y + h / 2);
    return y + h + U(8);
}
static void DrawBanner(void) {
    if (g_bannerH <= 0 || !WW_SHOW_AD_PLACEHOLDER) return;
    float y = g_H - g_bannerH - g_safeB; DrawRectangleRec(Rc(0, y, (float)g_W, g_bannerH), Rgba(0, 0, 0, 100));
    for (float x = U(6); x < g_W - U(6); x += U(14)) { DrawRectangleRec(Rc(x, y + U(3), U(7), U(1.5f)), Rgba(255, 255, 255, 90)); DrawRectangleRec(Rc(x, y + g_bannerH - U(4.5f), U(7), U(1.5f)), Rgba(255, 255, 255, 90)); }
    DrawTC("AD SPACE  (banner 320 x 50)", g_W / 2.0f, y + g_bannerH / 2, U(12), Rgba(255, 255, 255, 150));
}
static int MenuTheme(void) { return g_save.selTheme >= 0 ? g_save.selTheme : TH_FOREST; }

/* =====================================================================
   === 13. SCREENS
   ===================================================================== */

static void StartGame(Mode mode, int diff) {
    g_req.pending = 1; g_req.mode = mode; g_req.diff = diff; g_req.theme = g_save.selTheme; g_req.fog = g_save.fogPref;
    if (mode == M_DAILY || mode == M_ENDLESS) g_req.fog = 0;
    g_scr = SC_LOADING; g_loading = 3; g_navPending = 0; g_fadePhase = 0; g_fade = 0;
}

/* ---------- MENU ---------- */
static void ProfileBar(float x, float cy, float w) {
    float r = U(19); char b[40];
    Circ(x + r, cy, r + U(2), Hx(0x8a5a00)); Circ(x + r, cy, r, Hx(0xffc21f)); snprintf(b, sizeof(b), "%d", g_save.level); DrawTC(b, x + r, cy, U(17), Hx(0x4a2f00));
    float bx = x + r * 2 + U(8), bw = w - r * 2 - U(8), bh = U(12), k = Clampf((float)g_save.xp / XpNeeded(g_save.level), 0, 1);
    RRect(Rc(bx, cy - bh / 2 - U(3), bw, bh), bh / 2, Rgba(8, 12, 28, 175)); RRect(Rc(bx, cy - bh / 2 - U(3), Maxf(bh, bw * k), bh), bh / 2, Hx(0x38bdf8));
    snprintf(b, sizeof(b), "LEVEL %d   XP %d / %d", g_save.level, g_save.xp, XpNeeded(g_save.level)); DrawTL(b, bx + U(2), cy + U(12), U(10), Rgba(235, 240, 252, 210));
}
static int BigBtn(Rectangle r, const char *title, const char *sub, int icon, Color fill, int badge) {
    int down, click = BtnRaw(r, &down); BtnBody(r, fill, down, U(16));
    float oy = down ? U(2.5f) : 0, cy = r.y + oy + (r.height - U(4)) / 2, ic = (r.height - U(4)) * 0.62f, fs = (r.height - U(4)) * 0.36f;
    Circ(r.x + U(12) + ic / 2, cy, ic / 2, Rgba(0, 0, 0, 55)); DrawIcon(icon, r.x + U(12) + ic / 2, cy, ic * 0.72f, WHITE);
    float tx = r.x + U(12) + ic + U(12);
    if (sub && sub[0]) { DrawTLS(title, tx, cy - fs * 0.38f, fs, WHITE); DrawTL(sub, tx, cy + fs * 0.68f, fs * 0.5f, Rgba(255, 255, 255, 215)); } else DrawTLS(title, tx, cy, fs, WHITE);
    if (badge) { float bx = r.x + r.width - U(20), by = r.y + U(12); Circ(bx, by, U(9) + sinf(g_t * 6) * U(1), Hx(0xff3b3b)); DrawTC("!", bx, by, U(12), WHITE); }
    if (click) Sfx(SFX_CLICK);
    return click;
}
static void DrawLogo(Rectangle r) {
    float bob = sinf(g_t * 1.6f) * U(3), cx = r.x + r.width / 2, cy = r.y + r.height / 2;
    Glow(cx, cy, r.width * 0.95f, Alpha(THEMES[MenuTheme()].glow, 0.6f));
    DrawEllipse((int)cx, (int)(r.y + r.height + U(6)), r.width * 0.36f, U(6), Rgba(0, 0, 0, 80));
    if (g_logoOK) DrawTexturePro(g_logo, Rc(0, 0, (float)g_logo.width, (float)g_logo.height), Rc(r.x, r.y + bob, r.width, r.height), V2(0, 0), 0, WHITE);
    else { DrawTCS("WALL", cx, cy - r.height * 0.14f + bob, r.height * 0.34f, WHITE); DrawTCS("WALKER", cx, cy + r.height * 0.16f + bob, r.height * 0.34f, Hx(0xffc21f)); }
}
static void ScrMenu(void) {
    float top = g_safeT + U(6), areaB = AreaBottom(); char sub[64];
    ProfileBar(U(12), top + U(24), Minf(U(200), g_W * 0.5f)); CoinChip(g_W - U(10), top + U(24));
    Rectangle logo, col; float bh[4], gap = U(9); int rowY, landRow = 0;
    if (!g_land) {
        float y0 = top + U(56), need = U(60 + 58 + 54 + 48) + gap * 3 + U(14 + 66);
        float ls = Clampf(areaB - y0 - need - U(8), U(70), U(175));
        logo = Rc((g_W - ls) / 2, y0, ls, ls); float w = Minf(g_W - U(32), U(400));
        col = Rc((g_W - w) / 2, logo.y + ls + U(16), w, 0); bh[0] = U(60); bh[1] = U(58); bh[2] = U(54); bh[3] = U(48);
    } else {
        float availH = areaB - (top + U(52)), ls = Minf(Minf(U(210), availH * 0.86f), g_W * 0.38f);
        logo = Rc(g_W * 0.26f - ls / 2, top + U(52) + (availH - ls) / 2, ls, ls); float w = Minf(g_W * 0.42f, U(340));
        float rowYl = areaB - U(40); float h = Minf(U(54), (rowYl - U(34) - (top + U(54)) - gap * 3) / 4); bh[0] = bh[1] = bh[2] = bh[3] = h; landRow = (int)rowYl;
        col = Rc(g_W * 0.72f - w / 2, top + U(54), w, 0);
    }
    DrawLogo(logo);
    float y = col.y;
    int dailyNew = !DailyDone(); int st = DailyStreakShown();
    if (BigBtn(Rc(col.x, y, col.width, bh[0]), "CLASSIC", "4 sizes  |  beat the clock", IC_PLAY, Hx(0x22b45a), 0)) { g_modeSel = M_CLASSIC; Go(SC_DIFF); }
    y += bh[0] + gap;
    snprintf(sub, sizeof(sub), dailyNew ? "New maze today  |  Streak %d" : "Done today  |  Streak %d", st);
    if (BigBtn(Rc(col.x, y, col.width, bh[1]), "DAILY MAZE", sub, IC_FLAME, Hx(0xf08a12), dailyNew)) StartGame(M_DAILY, DIFF_HARD);
    y += bh[1] + gap;
    if (g_save.endlessBest > 0) snprintf(sub, sizeof(sub), "Best run: %d levels", g_save.endlessBest); else snprintf(sub, sizeof(sub), "How far can you go?");
    if (BigBtn(Rc(col.x, y, col.width, bh[2]), "ENDLESS", sub, IC_BOLT, Hx(0x7c4ddb), 0)) StartGame(M_ENDLESS, DIFF_MEDIUM);
    y += bh[2] + gap;
    if (BigBtn(Rc(col.x, y, col.width, bh[3]), "PRACTICE", "No timer  |  learn the tiles", IC_MAP, Hx(0x2f6fdb), 0)) { g_modeSel = M_PRACTICE; Go(SC_DIFF); }
    y += bh[3] + U(18); rowY = g_land ? landRow : (int)Minf(y + U(24), areaB - U(48));
    static const int ic[5] = { IC_CART, IC_CHART, IC_TROPHY, IC_GEAR, IC_HELP }; static const char *lb[5] = { "SHOP", "RECORDS", "TROPHIES", "SETTINGS", "HELP" };
    static const unsigned cc[5] = { 0xe0559a, 0x2f9fd6, 0xe0a410, 0x66708a, 0x22a58a };
    float rw = col.width / 5;
    for (int i = 0; i < 5; i++) {
        float cx = col.x + rw * (i + 0.5f);
        if (RBtn(cx, (float)rowY, g_land ? U(19) : U(22), ic[i], Hx(cc[i]), g_land ? U(21) : U(24))) { if (i == 4) { g_infoBack = SC_MENU; Go(SC_INFO); } else Go((Scr[]){ SC_SHOP, SC_RECORDS, SC_TROPHY, SC_SETTINGS }[i]); }
        DrawTC(lb[i], cx, rowY + (g_land ? U(29) : U(34)), U(9.5f), Rgba(235, 240, 252, 220));
    }
    (void)areaB;
}

/* ---------- DIFFICULTY ---------- */
static void Tag(float *x, float y, float maxX, const char *s, Color c) {
    float fs = U(9.5f), w = TextW(s, fs) + U(12);
    if (*x + w > maxX) return;
    RRect(Rc(*x, y - U(9), w, U(18)), U(9), Alpha(c, 0.28f)); DrawTC(s, *x + w / 2, y, fs, Lighter(c, 0.5f)); *x += w + U(5);
}
static int DiffCard(Rectangle r, int d, int practice) {
    const LevelSpec *s = &SPECS[d]; static const unsigned col[4] = { 0x2ecc71, 0x3b82f6, 0xff9f1a, 0xef4444 }; Color k = Hx(col[d]);
    int down, click = BtnRaw(r, &down); if (down) r.y += U(2);
    RRect(Rc(r.x, r.y + U(3.5f), r.width, r.height), U(16), Darker(k, 0.6f)); RRect(r, U(16), Mix(Hx(0x131a33), k, 0.2f));
    RRect(Rc(r.x + U(9), r.y + U(12), U(6), r.height - U(24)), U(3), k);
    float x = r.x + U(26), y = r.y; char b[64];
    DrawTLS(s->name, x, y + U(24), U(24), WHITE);
    snprintf(b, sizeof(b), "%d x %d cells", s->w, s->h); DrawTL(b, x + TextW(s->name, U(24)) + U(12), y + U(25), U(12), Rgba(230, 236, 250, 200));
    float ix = x;
    if (!practice) {
        DrawIcon(IC_CLOCK, ix + U(8), y + U(50), U(16), Hx(0x7df9ff)); snprintf(b, sizeof(b), "%s", TimeStr(s->timeLimit)); DrawTL(b, ix + U(20), y + U(50), U(13), WHITE); ix += U(20) + TextW(b, U(13)) + U(14);
        for (int i = 0; i < s->attempts; i++) DrawIcon(IC_HEART, ix + U(7) + i * U(15), y + U(50), U(13), Hx(0xff5a7a));
    } else DrawTL("No timer  |  unlimited tries", ix, y + U(50), U(12), Rgba(230, 236, 250, 210));
    float tx = x, ty = y + U(76), mx = r.x + r.width - U(70);
    Tag(&tx, ty, mx, "KEYS", Hx(0xffd23f)); if (s->sw) Tag(&tx, ty, mx, "SWITCHES", Hx(0xb46bff)); Tag(&tx, ty, mx, "PORTALS", Hx(0x35e0ff)); Tag(&tx, ty, mx, "ICE", Hx(0x9fd8ff)); Tag(&tx, ty, mx, "SPIKES", Hx(0xff8a8a));
    if (s->movers) Tag(&tx, ty, mx, "MOVING WALLS", Hx(0xffc21f)); if (s->decoys) Tag(&tx, ty, mx, "FAKE EXITS", Hx(0xff6f91)); if (s->oneways >= 3) Tag(&tx, ty, mx, "ONE-WAY", Hx(0x7df9ff));
    if (!practice && g_save.nbest[d] > 0) { snprintf(b, sizeof(b), "BEST %s", TimeStr(g_save.best[d][0].time)); DrawTR(b, r.x + r.width - U(14), y + U(24), U(11), Hx(0xffe066)); }
    Circ(r.x + r.width - U(34), y + r.height / 2 + U(8), U(19), Alpha(k, 0.95f)); DrawIcon(IC_PLAY, r.x + r.width - U(32), y + r.height / 2 + U(8), U(18), WHITE);
    if (click) Sfx(SFX_CLICK);
    return click;
}
static void ScrDiff(void) {
    int practice = g_modeSel == M_PRACTICE; float top = Header(practice ? "PRACTICE" : "CHOOSE SIZE", SC_MENU), areaB = AreaBottom();
    float w = Minf(g_W - U(24), U(520)), x0 = (g_W - w) / 2; Rectangle view = Rc(0, top, (float)g_W, areaB - top);
    static Scroll sc; float chipW = (w - U(6) * 3) / 4, chipH = U(38), cardH = U(108);
    float contentH = U(22) + 3 * (chipH + U(6)) + U(14) + U(58) + 4 * (cardH + U(10)) + U(14);
    ScrollBegin(&sc, view, contentH); float y = top - sc.off;
    DrawTL("WORLD", x0 + U(4), y + U(10), U(12), Rgba(230, 236, 250, 200)); y += U(22);
    for (int i = -1; i < TH_COUNT; i++) {
        int idx = i + 1, cx = idx % 4, cy = idx / 4; Rectangle r = Rc(x0 + cx * (chipW + U(6)), y + cy * (chipH + U(6)), chipW, chipH);
        int owned = i < 0 || (g_save.ownThemes & (1u << i)), sel = g_save.selTheme == i; int down, click = BtnRaw(r, &down);
        Color base = i < 0 ? Hx(0x66708a) : THEMES[i].accent; RRect(r, U(10), sel ? Mix(Hx(0x141a30), base, 0.55f) : Rgba(8, 12, 28, 170));
        if (sel) RRect(Rc(r.x, r.y + r.height - U(4), r.width, U(4)), U(2), base);
        if (i >= 0) { Circ(r.x + U(13), r.y + r.height / 2 - U(1), U(7), THEMES[i].bgB); Circ(r.x + U(13), r.y + r.height / 2 - U(1), U(4.5f), THEMES[i].accent); } else DrawIcon(IC_STAR, r.x + U(13), r.y + r.height / 2 - U(1), U(13), Hx(0xffd23f));
        DrawTC(i < 0 ? "RANDOM" : THEMES[i].name, r.x + r.width / 2 + U(8), r.y + r.height / 2 - U(1), U(9.5f), owned ? WHITE : Rgba(255, 255, 255, 120));
        if (!owned) DrawIcon(IC_LOCK, r.x + r.width - U(12), r.y + U(12), U(12), Rgba(255, 255, 255, 170));
        if (click) { if (owned) { g_save.selTheme = i; SaveStore(); Sfx(SFX_CLICK); } else Toast("Unlock this world in the SHOP", Hx(0xffd9a0), IC_LOCK); }
    }
    y += 3 * (chipH + U(6)) + U(14);
    Rectangle fr = Rc(x0, y, w, U(50)); Card(fr);
    DrawTL("FOG OF WAR", fr.x + U(14), fr.y + U(19), U(14), WHITE); DrawTL("See only nearby tiles. +30% rewards.", fr.x + U(14), fr.y + U(37), U(10.5f), Rgba(230, 236, 250, 190));
    if (Toggle(Rc(fr.x + fr.width - U(70), fr.y + U(10), U(56), U(30)), g_save.fogPref)) { g_save.fogPref = !g_save.fogPref; SaveStore(); }
    y += U(58);
    for (int d = 0; d < DIFF_COUNT; d++) {
        if (DiffCard(Rc(x0, y, w, cardH), d, practice)) StartGame(g_modeSel, d);
        y += cardH + U(10);
    }
    ScrollEnd(&sc, view, contentH);
}

/* ---------- SHOP ---------- */
static int g_shopTab;
static void MiniWorld(Rectangle r, int th) {
    const Theme *T = &THEMES[th]; RRect(r, U(10), T->bgB); float cw = r.width / 6, ch = r.height / 3.4f, ox = r.x + (r.width - cw * 5) / 2, oy = r.y + (r.height - ch * 3) / 2;
    for (int j = 0; j < 3; j++) for (int i = 0; i < 5; i++) DrawRectangleRec(Rc(ox + i * cw, oy + j * ch, cw, ch), ((i + j) & 1) ? T->floorA : T->floorB);
    DrawRectangleRec(Rc(ox + cw * 2 - 1, oy, U(3), ch * 2), T->wall); DrawRectangleRec(Rc(ox + cw * 2 - 1, oy + ch * 2 - 1, cw * 2, U(3)), T->wall); DrawRectangleRec(Rc(ox + cw * 4 - 1, oy + ch, U(3), ch * 2), T->wall);
    DrawRectangleLinesEx(Rc(ox, oy, cw * 5, ch * 3), U(3), T->wall); Circ(ox + cw * 4.5f, oy + ch * 2.5f, cw * 0.28f, T->glow); Circ(ox + cw * 0.5f, oy + ch * 0.5f, cw * 0.22f, T->accent);
}
static void ShopAction(int tab, int idx) {
    uint32_t *own = tab == 0 ? &g_save.ownChars : (tab == 1 ? &g_save.ownColors : &g_save.ownThemes); int *sel = tab == 0 ? &g_save.selChar : (tab == 1 ? &g_save.selColor : &g_save.selTheme);
    int price = tab == 0 ? CHAR_PRICE[idx] : (tab == 1 ? COL_PRICE[idx] : THEMES[idx].price), req = tab == 0 ? CHAR_LEVEL[idx] : 1; char b[64];
    if (*own & (1u << idx)) { *sel = idx; SaveStore(); return; }
    if (g_save.level < req) { snprintf(b, sizeof(b), "Reach level %d to unlock this", req); Toast(b, Hx(0xffd9a0), IC_LOCK); return; }
    if (g_save.coins < price) { Toast("Not enough coins - go collect some!", Hx(0xff8a8a), IC_COIN); Sfx(SFX_WRONG); return; }
    g_save.coins -= price; *own |= 1u << idx; *sel = idx; Sfx(SFX_BUY); Haptic(20); Toast("Unlocked and equipped!", Hx(0x3ddc84), IC_CHECK); AchCheck(); SaveStore();
}
static void ScrShop(void) {
    float top = Header("SHOP", SC_MENU), areaB = AreaBottom();
    float w = Minf(g_W - U(24), U(560)), x0 = (g_W - w) / 2; static const char *tabs[4] = { "HEROES", "COLORS", "WORLDS", "STORE" };
    int t = SegCtl(Rc(x0, top, w, U(38)), tabs, 4, g_shopTab); if (t >= 0) g_shopTab = t;
    top += U(48); Rectangle view = Rc(0, top, (float)g_W, areaB - top); static Scroll sc; int tab = g_shopTab; char b[64];
    if (tab == 3) {
        float contentH = 3 * U(104) + U(20); ScrollBegin(&sc, view, contentH); float y = top - sc.off;
        struct { const char *t, *d, *btn; int act; } rows[3] = { { "REMOVE ADS", "Removes banners and video ads forever.", "$2.99", 1 }, { "STARTER PACK", "+1000 coins and 2 exclusive colors.", "$1.99", 2 }, { "FREE COINS", "Watch a short video: +50 coins.", "WATCH", 3 } };
        for (int i = 0; i < 3; i++) {
            Rectangle r = Rc(x0, y, w, U(94)); Card(r); DrawIcon(i == 0 ? IC_LOCK : (i == 1 ? IC_STAR : IC_COIN), r.x + U(34), r.y + r.height / 2, U(34), i == 0 ? Hx(0x66708a) : Hx(0xffd23f));
            DrawTLS(rows[i].t, r.x + U(70), r.y + U(30), U(17), WHITE); DrawWrap(rows[i].d, r.x + U(70), r.y + U(46), w - U(190), U(11), U(14), Rgba(230, 236, 250, 200));
            int owned = (i == 0 && g_save.noAds) || (i == 1 && (g_save.packs & 1)); int soon = (i < 2 && !WW_IAP_ENABLED); int off = owned || soon || (i == 2 && !Ads_RewardedReady());
            const char *lab = owned ? "OWNED" : (soon ? "SOON" : rows[i].btn);
            if (BtnEx(Rc(r.x + r.width - U(104), r.y + U(28), U(92), U(40)), lab, IC_NONE, i == 2 ? Hx(0x22b45a) : Hx(0xf08a12), U(14), off)) { if (i == 2) Ads_ShowRewarded(REWARD_COINS); else Billing_Buy(i); }
            y += U(104);
        }
        ScrollEnd(&sc, view, contentH); return;
    }
    int n = tab == 0 ? CH_COUNT : (tab == 1 ? COL_COUNT : TH_COUNT), cols = w >= U(430) ? 3 : 2; float gap = U(10), cw = (w - gap * (cols - 1)) / cols, chh = U(172);
    int rows = (n + cols - 1) / cols; float contentH = rows * (chh + gap) + U(12);
    ScrollBegin(&sc, view, contentH);
    for (int i = 0; i < n; i++) {
        Rectangle r = Rc(x0 + (i % cols) * (cw + gap), top - sc.off + (i / cols) * (chh + gap), cw, chh); if (r.y > areaB || r.y + r.height < top) continue;
        uint32_t own = tab == 0 ? g_save.ownChars : (tab == 1 ? g_save.ownColors : g_save.ownThemes); int owned = (own >> i) & 1;
        int sel = tab == 0 ? g_save.selChar == i : (tab == 1 ? g_save.selColor == i : g_save.selTheme == i);
        Card(r); if (sel) RRect(Rc(r.x, r.y, r.width, r.height), U(16), Rgba(60, 220, 120, 40));
        float cx = r.x + r.width / 2, cy = r.y + U(58); const char *name; int price, req = 1;
        if (tab == 0) { name = CHAR_NAMES[i]; price = CHAR_PRICE[i]; req = CHAR_LEVEL[i]; DrawCharacter(i, PlayerColor(g_save.selColor, g_t), cx, cy, U(58), DIR_DOWN, g_t + i, 0, owned || g_save.level >= req ? 1.0f : 0.5f); }
        else if (tab == 1) { name = COL_NAMES[i]; price = COL_PRICE[i]; DrawCharacter(g_save.selChar, PlayerColor(i, g_t), cx, cy, U(58), DIR_DOWN, g_t + i, 0, 1.0f); }
        else { name = THEMES[i].name; price = THEMES[i].price; MiniWorld(Rc(r.x + U(12), r.y + U(16), r.width - U(24), U(84)), i); }
        DrawTC(name, cx, r.y + U(114), U(13), WHITE);
        Rectangle br = Rc(r.x + U(12), r.y + chh - U(46), r.width - U(24), U(38));
        if (sel) BtnEx(br, "EQUIPPED", IC_CHECK, Hx(0x22b45a), U(12), 1);
        else if (owned) { if (Btn(br, "EQUIP", IC_NONE, Hx(0x3b82f6), U(13))) ShopAction(tab, i); }
        else if (g_save.level < req) { snprintf(b, sizeof(b), "LEVEL %d", req); BtnEx(br, b, IC_LOCK, Hx(0x5b6376), U(12), 0) ? ShopAction(tab, i) : (void)0; }
        else { snprintf(b, sizeof(b), "%d", price); if (Btn(br, b, IC_COIN, g_save.coins >= price ? Hx(0xf08a12) : Hx(0x9a5a3a), U(14))) ShopAction(tab, i); }
    }
    ScrollEnd(&sc, view, contentH);
}

/* ---------- RECORDS ---------- */
static void StatTile(Rectangle r, const char *label, const char *val, int icon, Color c) {
    Card(r); DrawIcon(icon, r.x + U(22), r.y + r.height / 2, U(22), c);
    DrawTL(val, r.x + U(44), r.y + r.height / 2 - U(6), U(17), WHITE); DrawTL(label, r.x + U(44), r.y + r.height / 2 + U(13), U(10), Rgba(230, 236, 250, 190));
}
static void ScrRecords(void) {
    float top = Header("RECORDS", SC_MENU), areaB = AreaBottom(), w = Minf(g_W - U(24), U(520)), x0 = (g_W - w) / 2, gap = U(10);
    Rectangle view = Rc(0, top, (float)g_W, areaB - top); static Scroll sc; char b[64], v[32];
    float contentH = U(96 + 10) + 3 * U(58 + 10) + 4 * U(158 + 10) + U(80) + U(20);
    ScrollBegin(&sc, view, contentH); float y = top - sc.off;
    Rectangle pr = Rc(x0, y, w, U(96)); Card(pr); ProfileBar(pr.x + U(14), pr.y + U(38), pr.width - U(28));
    snprintf(b, sizeof(b), "%d item(s) owned  |  %d / %d trophies", OwnedCount(), PopCount(g_save.ach), ACH_COUNT); DrawTL(b, pr.x + U(16), pr.y + U(74), U(12), Rgba(230, 236, 250, 210));
    y += U(106);
    struct { const char *l; int val; int icon; unsigned col; } st[6] = {
        { "MAZES WON", g_save.stat[ST_WINS], IC_TROPHY, 0xffc21f }, { "GAMES PLAYED", g_save.stat[ST_PLAYS], IC_PLAY, 0x3ddc84 }, { "COINS COLLECTED", g_save.stat[ST_COINS], IC_COIN, 0xffd23f },
        { "KEYS FOUND", g_save.stat[ST_KEYS], IC_KEY, 0xff8a5f }, { "BEST DAILY STREAK", g_save.dailyBestStreak, IC_FLAME, 0xff9f43 }, { "ENDLESS BEST LEVEL", g_save.endlessBest, IC_BOLT, 0xb46bff } };
    float tw = (w - gap) / 2;
    for (int i = 0; i < 6; i++) { snprintf(v, sizeof(v), "%d", st[i].val); StatTile(Rc(x0 + (i % 2) * (tw + gap), y + (i / 2) * U(68), tw, U(58)), st[i].l, v, st[i].icon, Hx(st[i].col)); }
    y += 3 * U(68) + U(4);
    static const unsigned col[4] = { 0x2ecc71, 0x3b82f6, 0xff9f1a, 0xef4444 };
    for (int d = 0; d < DIFF_COUNT; d++) {
        Rectangle r = Rc(x0, y, w, U(158)); Card(r); RRect(Rc(r.x + U(10), r.y + U(12), U(5), U(24)), U(2.5f), Hx(col[d]));
        snprintf(b, sizeof(b), "%s  BEST TIMES", SPECS[d].name); DrawTLS(b, r.x + U(24), r.y + U(24), U(15), WHITE);
        if (g_save.bestMoves[d]) { snprintf(b, sizeof(b), "fewest moves: %d", g_save.bestMoves[d]); DrawTR(b, r.x + r.width - U(14), r.y + U(24), U(10.5f), Rgba(230, 236, 250, 190)); }
        for (int i = 0; i < TOP_N; i++) {
            float ry = r.y + U(50) + i * U(20);
            if (i < g_save.nbest[d]) { snprintf(b, sizeof(b), "%d.", i + 1); DrawTL(b, r.x + U(24), ry, U(12.5f), i == 0 ? Hx(0xffd23f) : WHITE); snprintf(b, sizeof(b), "%s", TimeStr(g_save.best[d][i].time)); DrawTL(b, r.x + U(50), ry, U(12.5f), i == 0 ? Hx(0xffd23f) : WHITE);
                snprintf(b, sizeof(b), "%d moves", g_save.best[d][i].moves); DrawTL(b, r.x + U(120), ry, U(11.5f), Rgba(230, 236, 250, 200)); }
            else { snprintf(b, sizeof(b), "%d.   --", i + 1); DrawTL(b, r.x + U(24), ry, U(12.5f), Rgba(255, 255, 255, 70)); }
        }
        y += U(168);
    }
    Rectangle dr = Rc(x0, y, w, U(70)); Card(dr); DrawIcon(IC_FLAME, dr.x + U(28), dr.y + dr.height / 2, U(30), Hx(0xff9f43)); DrawTLS("DAILY MAZE", dr.x + U(56), dr.y + U(24), U(15), WHITE);
    snprintf(b, sizeof(b), "streak %d   best streak %d   best time %s", DailyStreakShown(), g_save.dailyBestStreak, g_save.dailyBestTime > 0 ? TimeStr(g_save.dailyBestTime) : "--"); DrawTL(b, dr.x + U(56), dr.y + U(46), U(11), Rgba(230, 236, 250, 210));
    ScrollEnd(&sc, view, contentH);
}

/* ---------- TROPHIES ---------- */
static void ScrTrophy(void) {
    float top = Header("TROPHIES", SC_MENU), areaB = AreaBottom(), w = Minf(g_W - U(24), U(520)), x0 = (g_W - w) / 2;
    Rectangle view = Rc(0, top, (float)g_W, areaB - top); static Scroll sc; char b[64];
    float contentH = U(36) + ACH_COUNT * U(74) + U(10); ScrollBegin(&sc, view, contentH); float y = top - sc.off;
    snprintf(b, sizeof(b), "%d / %d earned", PopCount(g_save.ach), ACH_COUNT); DrawTCS(b, g_W / 2.0f, y + U(14), U(15), Hx(0xffd23f)); y += U(30);
    for (int i = 0; i < ACH_COUNT; i++) {
        Rectangle r = Rc(x0, y, w, U(66)); y += U(74); if (r.y > areaB || r.y + r.height < top) continue;
        int got = (g_save.ach >> i) & 1; int cur = Mini(g_save.stat[ACH[i].stat], ACH[i].target); Card(r);
        Circ(r.x + U(34), r.y + r.height / 2, U(23), got ? Hx(0x8a5a00) : Rgba(255, 255, 255, 30)); DrawIcon(IC_TROPHY, r.x + U(34), r.y + r.height / 2, U(28), got ? Hx(0xffd23f) : Rgba(255, 255, 255, 80));
        DrawTLS(ACH[i].name, r.x + U(68), r.y + U(19), U(14.5f), got ? WHITE : Rgba(255, 255, 255, 200)); DrawTL(ACH[i].desc, r.x + U(68), r.y + U(36), U(10.5f), Rgba(230, 236, 250, 190));
        float bw = w - U(68) - U(84), k = (float)cur / ACH[i].target; RRect(Rc(r.x + U(68), r.y + U(48), bw, U(8)), U(4), Rgba(255, 255, 255, 40)); if (k > 0) RRect(Rc(r.x + U(68), r.y + U(48), Maxf(U(8), bw * k), U(8)), U(4), got ? Hx(0x3ddc84) : Hx(0x38bdf8));
        snprintf(b, sizeof(b), "%d/%d", cur, ACH[i].target); DrawTL(b, r.x + U(68) + bw + U(8), r.y + U(52), U(10), Rgba(230, 236, 250, 200));
        snprintf(b, sizeof(b), "+%d", ACH[i].reward); DrawIcon(IC_COIN, r.x + r.width - U(52), r.y + U(20), U(14), Hx(0xffd23f)); DrawTL(b, r.x + r.width - U(42), r.y + U(20), U(12), got ? Rgba(255, 255, 255, 120) : Hx(0xffd23f));
        if (got) DrawIcon(IC_CHECK, r.x + r.width - U(30), r.y + U(46), U(16), Hx(0x3ddc84));
    }
    ScrollEnd(&sc, view, contentH);
}

/* ---------- SETTINGS ---------- */
static void ResetProgress(void) { SaveDefaults(&g_save); SaveStore(); Toast("Progress reset", Hx(0xffd9a0), IC_CHECK); }
static int Stepper(Rectangle r, int val) {                       /* returns -1 / +1 / 0 */
    int res = 0; float cy = r.y + r.height / 2;
    if (RBtn(r.x + U(16), cy, U(16), IC_MINUS, Hx(0x3b4460), U(16))) res = -1;
    float pw = r.width - U(72), pipW = pw / 10;
    for (int i = 0; i < 10; i++) RRect(Rc(r.x + U(40) + i * pipW + U(1.5f), cy - U(8), pipW - U(3), U(16)), U(3), i < val ? Hx(0x38bdf8) : Rgba(255, 255, 255, 40));
    if (RBtn(r.x + r.width - U(16), cy, U(16), IC_PLUS, Hx(0x3b4460), U(16))) res = 1;
    return res;
}
static void ScrSettings(void) {
    float top = Header("SETTINGS", SC_MENU), areaB = AreaBottom(), w = Minf(g_W - U(24), U(520)), x0 = (g_W - w) / 2;
    Rectangle view = Rc(0, top, (float)g_W, areaB - top); static Scroll sc; float rh = U(66), contentH = 9 * (rh + U(8)) + U(104); ScrollBegin(&sc, view, contentH); float y = top - sc.off;
    int ch = 0;
    Rectangle r = Rc(x0, y, w, rh); Card(r); DrawTL("MUSIC", r.x + U(14), r.y + U(18), U(13), WHITE);
    int d = Stepper(Rc(r.x + U(14), r.y + U(30), r.width - U(28), U(32)), g_save.musicVol); if (d) { g_save.musicVol = Clampi(g_save.musicVol + d, 0, 10); ch = 1; } y += rh + U(8);
    r = Rc(x0, y, w, rh); Card(r); DrawTL("SOUND EFFECTS", r.x + U(14), r.y + U(18), U(13), WHITE);
    d = Stepper(Rc(r.x + U(14), r.y + U(30), r.width - U(28), U(32)), g_save.sfxVol); if (d) { g_save.sfxVol = Clampi(g_save.sfxVol + d, 0, 10); ch = 1; Sfx(SFX_COIN); } y += rh + U(8);
    r = Rc(x0, y, w, U(54)); Card(r); DrawTL("VIBRATION", r.x + U(14), r.y + U(19), U(13), WHITE); DrawTL("Small buzzes on hits and bumps (Android)", r.x + U(14), r.y + U(37), U(10), Rgba(230, 236, 250, 180));
    if (Toggle(Rc(r.x + r.width - U(70), r.y + U(12), U(56), U(30)), g_save.haptics)) { g_save.haptics = !g_save.haptics; ch = 1; if (g_save.haptics) Haptic(30); } y += U(62);
    static const char *ctl[3] = { "BOTH", "D-PAD", "SWIPE" }; r = Rc(x0, y, w, rh); Card(r); DrawTL("CONTROLS", r.x + U(14), r.y + U(18), U(13), WHITE);
    int s = SegCtl(Rc(r.x + U(14), r.y + U(28), r.width - U(28), U(34)), ctl, 3, g_save.ctrl); if (s >= 0) { g_save.ctrl = s; ch = 1; } y += rh + U(8);
    static const char *sd[2] = { "RIGHT", "LEFT" }; r = Rc(x0, y, w, rh); Card(r); DrawTL("D-PAD POSITION", r.x + U(14), r.y + U(18), U(13), WHITE);
    s = SegCtl(Rc(r.x + U(14), r.y + U(28), r.width - U(28), U(34)), sd, 2, g_save.dpadSide); if (s >= 0) { g_save.dpadSide = s; ch = 1; } y += rh + U(8);
    static const char *sz[3] = { "SMALL", "MEDIUM", "BIG" }; r = Rc(x0, y, w, rh); Card(r); DrawTL("D-PAD SIZE", r.x + U(14), r.y + U(18), U(13), WHITE);
    s = SegCtl(Rc(r.x + U(14), r.y + U(28), r.width - U(28), U(34)), sz, 3, g_save.dpadSize); if (s >= 0) { g_save.dpadSize = s; ch = 1; } y += rh + U(8);
    r = Rc(x0, y, w, U(54)); Card(r); DrawTL("FOG OF WAR BY DEFAULT", r.x + U(14), r.y + U(19), U(13), WHITE); DrawTL("You can also switch it per game", r.x + U(14), r.y + U(37), U(10), Rgba(230, 236, 250, 180));
    if (Toggle(Rc(r.x + r.width - U(70), r.y + U(12), U(56), U(30)), g_save.fogPref)) { g_save.fogPref = !g_save.fogPref; ch = 1; } y += U(62);
    if (Btn(Rc(x0, y, w, U(46)), "HOW TO PLAY", IC_HELP, Hx(0x22a58a), U(15))) { g_infoBack = SC_SETTINGS; Go(SC_INFO); } y += U(56);
    if (Btn(Rc(x0, y, w, U(46)), "RESET ALL PROGRESS", IC_CROSS, Hx(0xc0392b), U(14))) g_dlg = 1; y += U(56);
    DrawTC("WallWalker v1.0   |   made with C and raylib", g_W / 2.0f, y + U(14), U(10.5f), Rgba(230, 236, 250, 140));
    DrawTC("Developer - Abhinav", g_W / 2.0f, y + U(30), U(10.5f), Rgba(230, 236, 250, 140));
    ScrollEnd(&sc, view, contentH); if (ch) SaveStore();
}

/* ---------- INFO / HOW TO PLAY ---------- */
static void LegendObj(float cx, float cy, float sz, int obj, int arg, float f) {
    const Theme *T = &THEMES[TH_FOREST]; RRect(Rc(cx - sz / 2, cy - sz / 2, sz, sz), U(8), T->floorA); DrawObject(obj, arg, cx, cy, sz, g_t, f, T->accent, T->glow);
}
static void LegendEdge(float cx, float cy, float sz, int kind) {
    const Theme *T = &THEMES[TH_FOREST]; RRect(Rc(cx - sz / 2, cy - sz / 2, sz, sz), U(8), T->floorA); float wt = sz * 0.2f, len = sz * 0.9f;
    Rectangle bar = Rc(cx - wt * 0.7f, cy - len / 2, wt * 1.4f, len);
    switch (kind) {
        case 0: DrawRectangleRec(Rc(cx - wt / 2, cy - sz / 2, wt, sz), T->wall); DrawRectangleRec(Rc(cx - wt / 2, cy - sz / 2, wt * 0.42f, sz), T->wallHi); break;
        case 1: RRect(bar, wt * 0.3f, Darker(Hx(KEYC[0]), 0.35f)); RRect(Rc(bar.x + wt * 0.15f, bar.y + wt * 0.15f, bar.width - wt * 0.3f, bar.height - wt * 0.3f), wt * 0.25f, Hx(KEYC[0])); DrawIcon(IC_LOCK, cx, cy, sz * 0.36f, WHITE); break;
        case 2: RRect(bar, wt * 0.3f, Darker(Hx(SWC[0]), 0.4f)); for (int i = 0; i < 5; i++) DrawRectangleRec(Rc(bar.x + wt * 0.08f, bar.y + (i + 0.5f) * len / 5 - wt * 0.22f, wt * 1.24f, wt * 0.44f), Hx(SWC[0])); break;
        case 3: RRect(bar, wt * 0.3f, Hx(0x3a2a10)); for (int i = 0; i < 5; i++) DrawRectangleRec(Rc(bar.x + wt * 0.1f, bar.y + (i + 0.5f) * len / 5 - wt * 0.3f, wt * 1.2f, wt * 0.6f), (i & 1) ? Hx(0xffc21f) : Hx(0x2a1f10)); break;
        case 4: { float a = sz * 0.28f; Glow(cx, cy, sz * 0.5f, Alpha(T->accent, 0.35f)); Tri(V2(cx + a, cy), V2(cx - a * 0.5f, cy - a * 0.9f), V2(cx - a * 0.5f, cy + a * 0.9f), T->accent); break; }
        case 5: DrawRectangleRec(Rc(cx - sz / 2, cy - sz / 2, sz, sz), Rgba(150, 220, 255, 150)); Ln(cx - sz * 0.3f, cy - sz * 0.1f, cx, cy - sz * 0.38f, U(2), WHITE); Ln(cx - sz * 0.05f, cy + sz * 0.38f, cx + sz * 0.35f, cy, U(2), WHITE); break;
        default: DrawRectangleRec(Rc(cx - sz / 2, cy - sz / 2, sz, sz), Rgba(10, 14, 30, 210)); Circ(cx, cy, sz * 0.22f, T->floorA); DrawRectangleRec(Rc(cx - sz / 2, cy - sz / 2, sz * 0.25f, sz), Rgba(0, 0, 0, 120)); break;
    }
}
static float Para(const char *s, float x, float y, float w, float fs, Color c) { return DrawWrap(s, x, y, w, fs, fs * 1.4f, c); }
static float InfoHead(const char *s, float x, float y, Color c) { DrawTLS(s, x, y + U(9), U(15), c); return U(26); }
static float InfoRow(float x, float y, float w, int kind, int obj, int arg, float f, const char *name, const char *desc) {
    float sz = U(40), h = Maxf(U(56), WrapHeight(desc, w - U(70), U(11.5f), U(16)) + U(30));
    Card(Rc(x, y, w, h)); float cy = y + h / 2;
    if (kind == 0) LegendObj(x + U(34), cy, sz, obj, arg, f); else LegendEdge(x + U(34), cy, sz, obj);
    DrawTLS(name, x + U(66), y + U(17), U(13.5f), WHITE); DrawWrap(desc, x + U(66), y + U(30), w - U(78), U(11.5f), U(16), Rgba(230, 236, 250, 215));
    return h + U(7);
}
static int g_infoPage;
static void ScrInfo(void) {
    float top = Header("HOW TO PLAY", g_infoBack), areaB = AreaBottom(), w = Minf(g_W - U(24), U(520)), x0 = (g_W - w) / 2;
    int page = g_infoPage; static const char *tabs[4] = { "PLAY", "TILES", "MECHANICS", "REWARDS" };
    int t = SegCtl(Rc(x0, top, w, U(36)), tabs, 4, page); if (t >= 0) g_infoPage = page = t;
    top += U(46); Rectangle view = Rc(0, top, (float)g_W, areaB - top); static Scroll sc[4]; static float ch[4] = { 900, 1300, 1100, 900 };
    ScrollBegin(&sc[page], view, ch[page]); float y0 = top - sc[page].off, y = y0, tw = w - U(8); Color mut = Rgba(235, 240, 252, 225), gold = Hx(0xffd23f);
    if (page == 0) {
        y += InfoHead("YOUR GOAL", x0, y, gold); y += Para("Guide your runner to the glowing exit before the timer runs out. Every maze is different, and every maze can always be finished.", x0 + U(4), y, tw, U(12.5f), mut) + U(12);
        y += InfoHead("CONTROLS", x0, y, gold); y += Para("Swipe anywhere on the maze, or press the D-pad buttons. Keep your finger down to keep moving. On a keyboard use the arrow keys or WASD. You can change all of this in Settings.", x0 + U(4), y, tw, U(12.5f), mut) + U(12);
        y += InfoHead("ZOOM AND LOOK AROUND", x0, y, gold); y += Para("Pinch with two fingers to zoom in and out, and drag with two fingers to look around. Zoom all the way out to see the whole maze and spot your runner. The + and - buttons on the right do the same, and the target button (or the arrow at the edge of the screen) takes you straight back to your runner. As soon as you move, the view follows the runner again.", x0 + U(4), y, tw, U(12.5f), mut) + U(12);
        y += InfoHead("THE BUTTONS", x0, y, gold);
        const struct { int ic; const char *t, *d; } bt[4] = { { IC_BULB, "HINT", "Shows the shortest way to the exit from where you stand. Costs 25 coins (or watch a video)." }, { IC_FLAG, "RESPAWN", "Jump back to your last checkpoint (or the start). Costs 10 seconds." }, { IC_MAP, "MAP", "Tap once to zoom out and see the whole maze. Tap again to snap back to where you're standing." }, { IC_SCROLL, "CLUES", "Rune scrolls you have read. They tell you which exit is real." } };
        for (int i = 0; i < 4; i++) { float h = Maxf(U(52), WrapHeight(bt[i].d, tw - U(66), U(11.5f), U(16)) + U(26)); Card(Rc(x0, y, w, h)); Circ(x0 + U(30), y + h / 2, U(19), Hx(0x3b4460)); DrawIcon(bt[i].ic, x0 + U(30), y + h / 2, U(22), WHITE);
            DrawTLS(bt[i].t, x0 + U(60), y + U(16), U(13.5f), WHITE); DrawWrap(bt[i].d, x0 + U(60), y + U(29), tw - U(66), U(11.5f), U(16), Rgba(230, 236, 250, 215)); y += h + U(7); }
        y += U(6); y += InfoHead("TIPS", x0, y, gold); y += Para("Dead ends waste time, but loops give you several routes. Grab clocks for extra seconds and coins for the shop. Checkpoints add time and let you continue after a time-out.", x0 + U(4), y, tw, U(12.5f), mut);
    } else if (page == 1) {
        y += InfoRow(x0, y, w, 0, OB_COIN, 0, 0, "COIN", "Collect them to buy heroes, colors and worlds.");
        y += InfoRow(x0, y, w, 0, OB_CLOCK, 0, 0, "CLOCK", "Adds 10 seconds to the timer.");
        y += InfoRow(x0, y, w, 0, OB_KEY, 0, 0, "KEY", "Opens every door of the same color. Keys are never used up.");
        y += InfoRow(x0, y, w, 0, OB_SWITCH, 0, 1, "SWITCH", "Toggles all gates of its color. Some gates open, some slam shut!");
        y += InfoRow(x0, y, w, 0, OB_TELE, 0, 0, "PORTAL", "Step in and pop out at its twin (same color).");
        y += InfoRow(x0, y, w, 0, OB_SPIKE, 0, 1, "SPIKES", "They pop up every few seconds. A hit costs 5 seconds. Time your run!");
        y += InfoRow(x0, y, w, 0, OB_CHECK, 0, 1, "CHECKPOINT", "Adds 5 seconds. Respawn here, or continue here after a time-out.");
        y += InfoRow(x0, y, w, 0, OB_CLUE, 0, 0, "CLUE SCROLL", "Read it to learn which of the exits is the real one.");
        y += InfoRow(x0, y, w, 0, OB_EXIT, 0, 0, "EXIT", "The way out! Some mazes have several exits with a question mark. Only one is real.");
        y += InfoRow(x0, y, w, 0, OB_FAKE, 0, 1, "FAKE EXIT", "Looks just like the exit. Step in and you lose 10 seconds while it collapses.");
    } else if (page == 2) {
        y += InfoRow(x0, y, w, 1, 0, 0, 0, "WALL", "Solid. Walls never move.");
        y += InfoRow(x0, y, w, 1, 1, 0, 0, "LOCKED DOOR", "Needs a key of the same color. Once you hold the key the door turns into a dotted line.");
        y += InfoRow(x0, y, w, 1, 2, 0, 0, "GATE", "Opens and closes when you press a switch of the same color. Watch out: pressing can lock you out of a shortcut too.");
        y += InfoRow(x0, y, w, 1, 3, 0, 0, "MOVING WALL", "Opens and closes on a timer. Wait for the gap - it blinks just before it shuts.");
        y += InfoRow(x0, y, w, 1, 4, 0, 0, "ONE-WAY ARROW", "You can only go through in the direction of the arrow.");
        y += InfoRow(x0, y, w, 1, 5, 0, 0, "ICE", "You keep sliding until you hit a wall or something stops you. You cannot turn in the middle!");
        y += InfoRow(x0, y, w, 1, 6, 0, 0, "FOG OF WAR", "Only tiles near you are visible. What you explored stays visible but dim.");
        y += U(6); y += InfoHead("FAIR PLAY", x0, y, gold); y += Para("Every maze is checked by the game so that it can be finished, and you can never get stuck for good: from any place you can reach, a way out still exists.", x0 + U(4), y, tw, U(12.5f), mut);
    } else {
        y += InfoHead("GAME MODES", x0, y, gold);
        y += Para("CLASSIC - four sizes, each with its own timer and limited attempts. DAILY - one maze for everybody, once a day. Build a streak for bonus coins. ENDLESS - mazes keep getting bigger and trickier; you have a few lives. PRACTICE - no timer, no rewards, learn the tiles.", x0 + U(4), y, tw, U(12.5f), mut) + U(12);
        y += InfoHead("STARS", x0, y, gold); for (int i = 0; i < 3; i++) DrawIcon(IC_STAR, x0 + U(20) + i * U(26), y + U(10), U(22), gold); y += U(26);
        y += Para("Finish using less than 40% of the time for 3 stars, less than 65% for 2 stars. More stars means more coins and XP.", x0 + U(4), y, tw, U(12.5f), mut) + U(12);
        y += InfoHead("LEVELS AND XP", x0, y, gold); y += Para("Every win gives XP. Each level up gives 20 coins, and some heroes unlock at higher levels.", x0 + U(4), y, tw, U(12.5f), mut) + U(12);
        y += InfoHead("COINS", x0, y, gold); y += Para("Coins you pick up in a maze are yours to keep, even if the timer runs out. Spend them on hints, heroes, colors and worlds in the shop.", x0 + U(4), y, tw, U(12.5f), mut) + U(12);
        y += InfoHead("TROPHIES", x0, y, gold); y += Para("Do special things to earn trophies and bonus coins. Check the trophy room from the main menu.", x0 + U(4), y, tw, U(12.5f), mut);
    }
    ch[page] = y - y0 + U(30); ScrollEnd(&sc[page], view, ch[page]);
}

/* ---------- dialogs + simulated ad ---------- */
static void DialogDraw(void) {
    if (!g_dlg) return; g_uiOn = 1; float sv = g_S; { float k = Minf(1.0f, (g_H - g_safeT - g_safeB - 12.0f * g_S) / (212.0f * g_S)); g_S = sv * k; } g_inputLock = g_inputLock > 0 ? g_inputLock : 0;
    DrawRectangle(0, 0, g_W, g_H, Rgba(0, 0, 0, 175)); float w = Minf(g_W - U(36), U(340)), h = U(200); Rectangle r = Rc((g_W - w) / 2, (g_H - h) / 2, w, h);
    RRect(Rc(r.x, r.y + U(4), w, h), U(20), Rgba(0, 0, 0, 120)); RRect(r, U(20), Hx(0x1a2140));
    const char *title = "", *msg = "", *ok = "OK", *no = "CANCEL";
    if (g_dlg == 1) { title = "RESET EVERYTHING?"; msg = "This erases your coins, unlocks, trophies and records. It cannot be undone."; ok = "RESET"; }
    if (g_dlg == 2) { title = "NOT ENOUGH COINS"; msg = "A hint costs 25 coins. Watch a short video to get one for free?"; ok = "WATCH VIDEO"; no = "NO THANKS"; }
    DrawTCS(title, r.x + w / 2, r.y + U(30), U(19), Hx(0xffd23f)); DrawWrap(msg, r.x + U(22), r.y + U(56), w - U(44), U(12.5f), U(18), Rgba(235, 240, 252, 230));
    if (Btn(Rc(r.x + U(16), r.y + h - U(62), w / 2 - U(22), U(46)), no, IC_NONE, Hx(0x55607a), U(13))) g_dlg = 0;
    if (Btn(Rc(r.x + w / 2 + U(6), r.y + h - U(62), w / 2 - U(22), U(46)), ok, IC_NONE, g_dlg == 1 ? Hx(0xc0392b) : Hx(0x22b45a), U(13))) {
        if (g_dlg == 1) ResetProgress(); else if (g_dlg == 2) Ads_ShowRewarded(REWARD_HINT);
        g_dlg = 0;
    }
    g_S = sv;
}
static void DrawAdOverlay(void) {
    if (!g_ad.active) return; g_uiOn = 1; g_ad.t += g_dt;
    DrawRectangle(0, 0, g_W, g_H, Hx(0x0d1020)); float cx = g_W / 2.0f, cy = g_H / 2.0f;
    for (int i = 0; i < 6; i++) Glow(cx + cosf(g_t + i) * U(90), cy + sinf(g_t * 0.8f + i * 1.3f) * U(90), U(120), Rgba(80 + i * 25, 100, 255 - i * 30, 90));
    DrawTCS(g_ad.kind == 0 ? "VIDEO AD" : "AD", cx, cy - U(60), U(30), WHITE); DrawTC("(simulated - your real ad SDK goes here)", cx, cy - U(30), U(11), Rgba(255, 255, 255, 170));
    float need = g_ad.kind == 0 ? 3.0f : 2.0f; char b[48];
    if (g_ad.t < need) { snprintf(b, sizeof(b), "%s in %d...", g_ad.kind == 0 ? "Reward" : "Closing", (int)ceilf(need - g_ad.t)); DrawTC(b, cx, cy + U(10), U(16), WHITE); Arc(cx, cy + U(64), U(20), U(26), -90, -90 + 360 * (g_ad.t / need), Hx(0x38bdf8)); }
    else if (Btn(Rc(cx - U(100), cy + U(20), U(200), U(52)), g_ad.kind == 0 ? "CLAIM REWARD" : "CLOSE", IC_NONE, Hx(0x22b45a), U(16))) { g_ad.active = 0; if (g_ad.kind == 0) Ads_Granted(g_ad.what); }
}

/* ---------- GAME SCREEN ---------- */
typedef struct { Rectangle hud, view, dpad[4], dpadBox, act[4]; int showDpad, nact; float btn, actR; } GameLayoutT;
static GameLayoutT GL;
typedef struct { float x, y; int id; } Pt;
static Pt g_pts[10]; static int g_npts;
static float g_holdT, g_pendT; static int g_holdDir = -1, g_pendDir = -1, g_swipeOn, g_starSnd; static float g_swipeX, g_swipeY;

static void GatherPointers(void) {
    g_npts = 0;
#if WW_USE_TOUCH
    int n = GetTouchPointCount(); for (int i = 0; i < n && i < 10; i++) { Vector2 p = GetTouchPosition(i); g_pts[g_npts].x = p.x; g_pts[g_npts].y = p.y; g_pts[g_npts].id = GetTouchPointId(i); g_npts++; }
#else
    if (g_ptr.down) { g_pts[0].x = g_ptr.x; g_pts[0].y = g_ptr.y; g_pts[0].id = 0; g_npts = 1; }
#endif
}

static void GameLayoutCompute(const Run *r) {
    float areaB = AreaBottom(); static const float sizes[3] = { 54, 64, 76 };
    GL.showDpad = g_save.ctrl != 2; GL.btn = U(sizes[Clampi(g_save.dpadSize, 0, 2)]); GL.actR = U(27);
    float btn = GL.btn, gap = U(4), dp = btn * 3 + gap * 2; int right = g_save.dpadSide == 0; GL.nact = r->mz.nclue > 0 ? 4 : 3;
    float hudH = g_land ? U(48) : U(84); GL.hud = Rc(0, g_safeT, (float)g_W, hudH); float vy = GL.hud.y + hudH;
    float bx = right ? g_W - U(10) - dp : U(10), by = areaB - U(8) - dp;
    if (!g_land) GL.view = Rc(0, vy, (float)g_W, areaB - (GL.showDpad ? dp + U(18) : U(76)) - vy);
    else if (GL.showDpad) { float padW = dp + U(20), actW = GL.actR * 4 + U(30), lft = right ? actW : padW, rgt = right ? padW : actW; GL.view = Rc(lft, vy, (float)g_W - lft - rgt, areaB - vy); }
    else GL.view = Rc(0, vy, (float)g_W, areaB - U(76) - vy);
    GL.dpadBox = Rc(bx, by, dp, dp);
    GL.dpad[DIR_UP] = Rc(bx + btn + gap, by, btn, btn); GL.dpad[DIR_DOWN] = Rc(bx + btn + gap, by + 2 * (btn + gap), btn, btn);
    GL.dpad[DIR_LEFT] = Rc(bx, by + btn + gap, btn, btn); GL.dpad[DIR_RIGHT] = Rc(bx + 2 * (btn + gap), by + btn + gap, btn, btn);
    float R = GL.actR;
    if (GL.showDpad) {
        float areaW = g_W - dp - U(20); if (!g_land) R = Minf(R, (areaW - U(12)) / 4); GL.actR = R; float cx0 = right ? U(10) + areaW / 2 : dp + U(10) + areaW / 2, cy0 = by + dp / 2;
        if (g_land) { cx0 = right ? U(16) + R * 2 + U(8) : g_W - U(16) - R * 2 - U(8); }
        for (int i = 0; i < 4; i++) GL.act[i] = Rc(cx0 + ((i & 1) ? 1 : -1) * (R + U(4)) - R, cy0 + ((i >> 1) ? 1 : -1) * (R + U(4)) - R + (g_land ? U(0) : 0), R * 2, R * 2);
        if (GL.nact == 3) GL.act[3] = Rc(-500, -500, 1, 1);
    } else {
        float cx0 = g_W / 2.0f, cy0 = areaB - U(40); for (int i = 0; i < 4; i++) GL.act[i] = Rc(cx0 + (i - 1.5f) * (R * 2 + U(14)) - R, cy0 - R, R * 2, R * 2);
    }
}
static int OverPad(float x, float y) {
    Vector2 p = V2(x, y);
    if (GL.showDpad) for (int i = 0; i < 4; i++) { Rectangle e = GL.dpad[i]; e.x -= U(3); e.y -= U(3); e.width += U(6); e.height += U(6); if (CheckCollisionPointRec(p, e)) return i; }
    return -1;
}
static int OverAction(float x, float y) { for (int i = 0; i < GL.nact; i++) if (CheckCollisionPointRec(V2(x, y), GL.act[i])) return 1; return 0; }

static void DrawDpad(void) {
    if (!GL.showDpad) return; float alpha = g_land ? 0.72f : 0.95f, btn = GL.btn;
    static const float dirs[4][2] = { { 0, -1 }, { 0, 1 }, { -1, 0 }, { 1, 0 } };
    if (!g_land) RRect(Rc(GL.dpadBox.x - U(6), GL.dpadBox.y - U(6), GL.dpadBox.width + U(12), GL.dpadBox.height + U(12)), U(26), Rgba(6, 10, 24, 120));
    Circ(GL.dpadBox.x + GL.dpadBox.width / 2, GL.dpadBox.y + GL.dpadBox.height / 2, btn * 0.32f, Rgba(255, 255, 255, 24));
    for (int d = 0; d < 4; d++) {
        Rectangle r = GL.dpad[d]; int down = 0; for (int i = 0; i < g_npts; i++) if (CheckCollisionPointRec(V2(g_pts[i].x, g_pts[i].y), r)) down = 1;
        float oy = down ? U(2) : 0; RRect(Rc(r.x, r.y + U(3), r.width, r.height), U(14), Rgba(0, 0, 0, (int)(110 * alpha)));
        RRect(Rc(r.x, r.y + oy, r.width, r.height), U(14), down ? Rgba(90, 150, 255, (int)(255 * alpha)) : Rgba(44, 56, 96, (int)(255 * alpha)));
        RRect(Rc(r.x + U(3), r.y + oy + U(2), r.width - U(6), r.height * 0.42f), U(11), Rgba(255, 255, 255, 30));
        float cx = r.x + r.width / 2, cy = r.y + oy + r.height / 2, a = btn * 0.2f, dx = dirs[d][0], dy = dirs[d][1];
        Tri(V2(cx + dx * a, cy + dy * a), V2(cx - dx * a * 0.6f - dy * a, cy - dy * a * 0.6f + dx * a), V2(cx - dx * a * 0.6f + dy * a, cy - dy * a * 0.6f - dx * a), Rgba(255, 255, 255, 235));
    }
}

/* ---------- ZOOM: two-finger pinch (zoom + look around), mouse wheel, +/- buttons ---------- */
static int g_swipeBlock;                         /* 1 while 2+ fingers are down: no accidental swipe-moves */
static float g_pinchD0, g_pinchZ0, g_pinchAwR, g_pinchAwC;

static void ZoomInput(Run *r, int active) {
    View *v = &g_v; int idx[2], nc = 0;
    if (g_npts >= 2) g_swipeBlock = 1; else if (g_npts == 0) g_swipeBlock = 0;
    if (!active) { g_pinch = 0; return; }
    if (v->cs <= 0) return;                       /* view not set up yet (first frame) */
    for (int i = 0; i < g_npts && nc < 2; i++) {  /* the two fingers must be on the maze, not on the D-pad / buttons */
        Vector2 p = V2(g_pts[i].x, g_pts[i].y);
        if (!CheckCollisionPointRec(p, GL.view) || OverPad(p.x, p.y) >= 0 || OverAction(p.x, p.y)) continue;
        idx[nc++] = i;
    }
    if (nc >= 2) {
        Vector2 a = V2(g_pts[idx[0]].x, g_pts[idx[0]].y), b = V2(g_pts[idx[1]].x, g_pts[idx[1]].y);
        float d = sqrtf(Sq(a.x - b.x) + Sq(a.y - b.y)), mx = (a.x + b.x) / 2, my = (a.y + b.y) / 2;
        if (!g_pinch) {
            if (d < U(16)) return;                /* fingers too close together to measure */
            g_pinch = 1; g_pinchD0 = d; g_pinchZ0 = r->zoomCur;
            r->overview = 0; r->zoom = r->zoomCur; r->freeLook = 1;                         /* leaving MAP mode keeps what you see */
            g_pinchAwC = (mx - (v->ox - v->shx)) / v->cs; g_pinchAwR = (my - (v->oy - v->shy)) / v->cs;   /* maze spot under your fingers */
        }
        float zn = Clampf(g_pinchZ0 * d / g_pinchD0, v->zMin, v->zMax), csn = v->csDef * zn;
        r->zoom = r->zoomCur = zn; r->freeLook = 1;
        r->lookC = g_pinchAwC - (mx - (GL.view.x + GL.view.width / 2)) / csn;               /* keeps that spot under your fingers: pinch + drag */
        r->lookR = g_pinchAwR - (my - (GL.view.y + GL.view.height / 2)) / csn;
        return;
    }
    g_pinch = 0;
    float wh = GetMouseWheelMove();                /* desktop testing: wheel zooms around the mouse pointer */
    Vector2 mp = GetMousePosition();
    if (wh != 0 && CheckCollisionPointRec(mp, GL.view)) {
        if (r->overview) { r->overview = 0; r->zoom = r->zoomCur; }
        float awC = (mp.x - (v->ox - v->shx)) / v->cs, awR = (mp.y - (v->oy - v->shy)) / v->cs;
        float zn = Clampf(r->zoomCur * powf(1.18f, wh), v->zMin, v->zMax), csn = v->csDef * zn;
        r->zoom = r->zoomCur = zn; r->freeLook = 1;
        r->lookC = awC - (mp.x - (GL.view.x + GL.view.width / 2)) / csn; r->lookR = awR - (mp.y - (GL.view.y + GL.view.height / 2)) / csn;
    }
    if (IsKeyPressed(KEY_EQUAL) || IsKeyPressed(KEY_KP_ADD)) ZoomStep(r, 1.35f);
    if (IsKeyPressed(KEY_MINUS) || IsKeyPressed(KEY_KP_SUBTRACT)) ZoomStep(r, 1.0f / 1.35f);
}

static int ZBtn(float cx, float cy, float rad, int icon) {   /* small translucent round button */
    int down, click = BtnRaw(Rc(cx - rad, cy - rad, rad * 2, rad * 2), &down);
    Circ(cx, cy, rad, Rgba(8, 12, 28, down ? 235 : 175)); Arc(cx, cy, rad - U(1.2f), rad, 0, 360, Rgba(255, 255, 255, 80));
    DrawIcon(icon, cx, cy, rad * 1.05f, Rgba(255, 255, 255, 240));
    if (click) Sfx(SFX_CLICK);
    return click;
}
static void DrawZoomButtons(Run *r) {
    Rectangle vp = GL.view; float R = U(16), x = vp.x + vp.width - R - U(8), gap = R * 2 + U(8), cy = vp.y + vp.height * 0.5f;
    if (vp.height < gap * 3 + R * 2) return;      /* tiny view: no room */
    if (ZBtn(x, cy - gap, R, IC_PLUS)) ZoomStep(r, 1.35f);
    if (ZBtn(x, cy, R, IC_MINUS)) ZoomStep(r, 1.0f / 1.35f);
    if (ZBtn(x, cy + gap, R, IC_LOCATE)) ZoomLocate(r);
}
/* when you have looked away from the runner: an arrow on the edge of the view points to him - tap it to jump back */
static void DrawLocator(Run *r) {
    Rectangle vp = g_v.vp; float px = CX(r->vc + 0.5f), py = CY(r->vr + 0.5f), m = U(8);
    if (px >= vp.x + m && px <= vp.x + vp.width - m && py >= vp.y + m && py <= vp.y + vp.height - m) return;
    float cx = vp.x + vp.width / 2, cy = vp.y + vp.height / 2, dx = px - cx, dy = py - cy, R = U(18);
    float ix = Maxf(1.0f, vp.width / 2 - R - U(6)), iy = Maxf(1.0f, vp.height / 2 - R - U(6));
    float sx = fabsf(dx) > 0.001f ? ix / fabsf(dx) : 1e9f, sy = fabsf(dy) > 0.001f ? iy / fabsf(dy) : 1e9f, k = Minf(Minf(sx, sy), 1.0f);
    float mx = cx + dx * k, my = cy + dy * k, len = sqrtf(dx * dx + dy * dy); if (len < 0.001f) return;
    float ux = dx / len, uy = dy / len, pulse = 0.5f + 0.5f * sinf(g_t * 6.0f);
    int down, click = BtnRaw(Rc(mx - R, my - R, R * 2, R * 2), &down);
    Color tint = PlayerColor(g_save.selColor, g_t);
    Circ(mx, my, R * (1.18f + 0.1f * pulse), Alpha(tint, 0.35f)); Circ(mx, my, R, Rgba(8, 12, 28, 235)); Arc(mx, my, R - U(2.5f), R, 0, 360, tint);
    DrawCharacter(g_save.selChar, tint, mx, my, R * 1.15f, DIR_DOWN, g_t, 0, 1.0f);
    float a = R * 0.45f, tx = mx + ux * (R + U(7)), ty = my + uy * (R + U(7));         /* arrow head on the outer side */
    Tri(V2(tx + ux * a, ty + uy * a), V2(tx - uy * a * 0.9f, ty + ux * a * 0.9f), V2(tx + uy * a * 0.9f, ty - ux * a * 0.9f), Alpha(WHITE, 0.95f));
    if (click) { Sfx(SFX_CLICK); ZoomLocate(r); }
}

/* direction the player asked for this frame (keyboard, D-pad or swipe), or -1 */
static int PollMove(Run *r) {
    int dir = -1, kd = -1;
    if (IsKeyDown(KEY_UP) || IsKeyDown(KEY_W)) kd = DIR_UP; else if (IsKeyDown(KEY_DOWN) || IsKeyDown(KEY_S)) kd = DIR_DOWN;
    else if (IsKeyDown(KEY_LEFT) || IsKeyDown(KEY_A)) kd = DIR_LEFT; else if (IsKeyDown(KEY_RIGHT) || IsKeyDown(KEY_D)) kd = DIR_RIGHT;
    int dd = -1; for (int i = 0; i < g_npts && dd < 0; i++) dd = OverPad(g_pts[i].x, g_pts[i].y);
    int held = kd >= 0 ? kd : dd;
    if (held >= 0) {
        if (held != g_holdDir) { g_holdDir = held; g_holdT = 0; dir = held; }
        else { g_holdT += g_dt; if (g_holdT >= 0.22f) { g_holdT -= 0.09f; dir = held; } }
    } else g_holdDir = -1;
    if (g_swipeBlock || g_pinch) g_swipeOn = 0;
    if (g_save.ctrl != 1 && !g_swipeBlock && !g_pinch) {                      /* swipe */
        int inView = CheckCollisionPointRec(V2(g_ptr.x, g_ptr.y), GL.view);
        if (g_ptr.pressed && inView && g_uiHot < 0 && OverPad(g_ptr.x, g_ptr.y) < 0 && !OverAction(g_ptr.x, g_ptr.y)) { g_swipeOn = 1; g_swipeX = g_ptr.x; g_swipeY = g_ptr.y; }
        if (!g_ptr.down) g_swipeOn = 0;
        if (g_swipeOn && dir < 0) {
            float dx = g_ptr.x - g_swipeX, dy = g_ptr.y - g_swipeY, thr = U(24);
            if (fmaxf(fabsf(dx), fabsf(dy)) >= thr) { dir = fabsf(dx) > fabsf(dy) ? (dx > 0 ? DIR_RIGHT : DIR_LEFT) : (dy > 0 ? DIR_DOWN : DIR_UP); g_swipeX = g_ptr.x; g_swipeY = g_ptr.y; }
        }
    }
    if (dir >= 0) { g_pendDir = dir; g_pendT = 0.16f; }                       /* remember it briefly if the runner is still busy */
    if (g_pendDir >= 0) { g_pendT -= g_dt; if (g_pendT < 0) g_pendDir = -1; }
    (void)r; return g_pendDir;
}
static int RunBusy(const Run *r) { return r->nseg - r->shead > 2 || r->winPending; }

static void HudChip(float *x, float cy, int icon, Color c, const char *s, float fs) {
    DrawIcon(icon, *x + U(8), cy, U(16), c); DrawTL(s, *x + U(19), cy, fs, WHITE); *x += U(19) + TextW(s, fs) + U(12);
}
static void DrawHud(Run *r) {
    Rectangle h = GL.hud; const Theme *T = &THEMES[r->theme]; char b[64];
    DrawRectangleGradientV(0, 0, g_W, (int)(h.y + h.height), Rgba(6, 10, 24, 225), Rgba(6, 10, 24, 170));
    float cy1 = g_land ? h.y + h.height / 2 : h.y + U(28);
    if (RBtn(U(26), cy1, U(18), IC_PAUSE, Hx(0x3b4460), U(17))) { r->paused = 1; SaveStore(); }
    float frac = r->practice ? 1.0f : Clampf(r->timeLeft / r->timeLimit, 0, 1); Color tc = WHITE; float pulse = 1;
    if (!r->practice) { if (r->timeLeft < 10) { tc = Hx(0xff5a5f); pulse = 1.0f + 0.07f * sinf(g_t * 12); } else if (frac < 0.25f) tc = Hx(0xffb02e); }
    snprintf(b, sizeof(b), "%s", TimeStr(r->practice ? r->elapsed + 0.99f : r->timeLeft));
    float tfs = (g_land ? U(24) : U(30)) * pulse, tcx = g_land ? U(102) : g_W / 2.0f;
    DrawIcon(IC_CLOCK, tcx - TextW(b, tfs) / 2 - U(16), cy1, U(20), tc); DrawTCS(b, tcx + U(6), cy1, tfs, tc);
    Color bar = frac < 0.25f ? Hx(0xff5a5f) : Hx(0x38bdf8);
    float by = g_land ? h.y + h.height - U(7) : h.y + U(51), bx = g_land ? U(50) : U(14), bw = g_land ? U(104) : g_W - U(28);
    RRect(Rc(bx, by, bw, U(6)), U(3), Rgba(255, 255, 255, 40)); if (frac > 0.005f) RRect(Rc(bx, by, Maxf(U(6), bw * frac), U(6)), U(3), bar);
    const char *lab = r->mode == M_DAILY ? "DAILY" : (r->mode == M_ENDLESS ? "ENDLESS" : (r->mode == M_PRACTICE ? "PRACTICE" : SPECS[r->diff].name));
    char label[40]; if (r->mode == M_ENDLESS) snprintf(label, sizeof(label), "LEVEL %d", r->level); else snprintf(label, sizeof(label), "%s", lab);
    float rowY = g_land ? cy1 : h.y + U(68), x = g_land ? U(176) : U(14), fs = U(12.5f);
    if (r->attemptsMax > 1 && !r->practice) { for (int i = 0; i < r->attemptsMax; i++) DrawIcon(IC_HEART, x + U(8) + i * U(17), rowY, U(15), i < r->attemptsLeft ? Hx(0xff5a7a) : Rgba(255, 255, 255, 50)); x += r->attemptsMax * U(17) + U(8); }
    snprintf(b, sizeof(b), "%d", r->moves); HudChip(&x, rowY, IC_PLAY, Hx(0x9ad0ff), b, fs);
    snprintf(b, sizeof(b), "%d", r->coins); HudChip(&x, rowY, IC_COIN, Hx(0xffd23f), b, fs);
    for (int k = 0; k < r->mz.nkeys; k++) { DrawIcon(IC_KEY, x + U(9), rowY, U(17), (r->ps.keys >> k) & 1 ? Hx(KEYC[k]) : Rgba(255, 255, 255, 45)); x += U(21); }
    for (int k = 0; k < r->mz.nsw; k++) { Circ(x + U(6), rowY, U(5.5f), (r->ps.sw >> k) & 1 ? Hx(SWC[k]) : Rgba(255, 255, 255, 45)); x += U(15); }
    if (g_land) DrawTR(label, g_W - U(12), cy1, U(13), Hx(0xffd23f));
    else { DrawTR(label, g_W - U(14), cy1, U(14), Hx(0xffd23f)); DrawTR(r->fog ? "FOG ON" : THEMES[r->theme].name, g_W - U(14), rowY, U(10.5f), Rgba(235, 240, 252, 190)); }
    (void)T;
}

static void DrawActions(Run *r) {
    const int ic[4] = { IC_BULB, IC_FLAG, IC_MAP, IC_SCROLL }; const unsigned col[4] = { 0xf0a010, 0x2f9f6a, 0x3b82f6, 0x9b6bff }; char b[16];
    for (int i = 0; i < GL.nact; i++) {
        Rectangle a = GL.act[i]; float cx = a.x + a.width / 2, cy = a.y + a.height / 2; int on = (i == 0 && r->hintOn) || (i == 2 && r->overview) || (i == 3 && r->showClues);
        if (RBtn(cx, cy, GL.actR, ic[i], on ? Lighter(Hx(col[i]), 0.25f) : Hx(col[i]), GL.actR * 1.0f)) {
            if (i == 0) { if (r->hintOn) r->hintOn = 0; else if (!RunHint(r, 0)) { if (Ads_RewardedReady()) g_dlg = 2; else Toast("Not enough coins for a hint", Hx(0xff8a8a), IC_COIN); } }
            else if (i == 1) { if (r->hasCp || r->moves > 0) RunRespawn(r); }
            else if (i == 2) {
                if (g_t - r->lastMapTapT < 0.35f) ZoomLocate(r);                                      /* 2nd quick tap: snap back to the player */
                else { r->overview = 1; r->freeLook = 0; r->lastMapTapT = g_t; }                     /* 1st tap: zoom out to the whole map */
            } else r->showClues = !r->showClues;
        }
        if (i == 0) snprintf(b, sizeof(b), r->practice ? "FREE" : "%d", HINT_COST); else if (i == 1) snprintf(b, sizeof(b), r->practice ? "" : "-10s"); else b[0] = 0;
        if (b[0]) { float w = TextW(b, U(9.5f)) + U(10); RRect(Rc(cx - w / 2, cy + GL.actR - U(7), w, U(15)), U(7.5f), Rgba(6, 10, 24, 230)); if (i == 0 && !r->practice) DrawIcon(IC_COIN, cx - w / 2 + U(7), cy + GL.actR + U(0.5f), U(9), Hx(0xffd23f)); DrawTC(b, cx + (i == 0 && !r->practice ? U(4) : 0), cy + GL.actR + U(0.5f), U(9.5f), WHITE); }
    }
}

static void DrawClues(Run *r) {
    if (!r->showClues || r->mz.nclue == 0) return;
    float w = Minf(g_W - U(24), U(420)), x = (g_W - w) / 2, y = GL.view.y + U(8), textW = w - U(24), fs = U(12);
    float h = U(36); for (int i = 0; i < r->mz.nclue; i++) h += ((r->cluesRead >> i) & 1) ? WrapHeight(r->mz.clue[i], textW - U(20), fs, U(16)) + U(8) : U(24);
    RRect(Rc(x, y, w, h), U(14), Rgba(24, 18, 8, 235)); RRect(Rc(x, y, w, U(3)), U(1.5f), Hx(0xffd9a0)); DrawIcon(IC_SCROLL, x + U(20), y + U(20), U(18), Hx(0xffd9a0)); DrawTLS("CLUES", x + U(38), y + U(20), U(13), Hx(0xffd9a0));
    if (RBtn(x + w - U(20), y + U(20), U(13), IC_CROSS, Hx(0x5b4a30), U(12))) r->showClues = 0;
    float cy = y + U(38);
    for (int i = 0; i < r->mz.nclue; i++) {
        char b[16]; snprintf(b, sizeof(b), "%d.", i + 1);
        if ((r->cluesRead >> i) & 1) { DrawTL(b, x + U(14), cy + U(8), fs, Hx(0xffd9a0)); cy += DrawWrap(r->mz.clue[i], x + U(32), cy, textW - U(20), fs, U(16), WHITE) + U(8); }
        else { DrawTL(b, x + U(14), cy + U(8), fs, Rgba(255, 217, 160, 120)); DrawTL("??? (find the scroll)", x + U(32), cy + U(8), fs, Rgba(255, 255, 255, 110)); cy += U(24); }
    }
}
static int g_toastLeft;
static void ToastsDraw(float topY) {
    for (int i = 0; i < g_ntoast; i++) {
        ToastMsg *t = &g_toast[i]; float k = Clampf(t->life / 0.3f, 0, 1) * Clampf((3.2f - t->life) / 0.2f + 0.0f, 0, 1); if (k <= 0) continue;
        float fs = Minf(U(12.5f), (g_W - U(24) - U(52)) / Maxf(1.0f, TextW(t->s, 1.0f))), tw = TextW(t->s, fs);
        Rectangle r = Rc(g_toastLeft ? U(10) : g_W / 2.0f - (tw + U(52)) / 2, topY + i * U(38) - (1 - k) * U(10), tw + U(52), U(32));
        RRect(r, U(16), Rgba(10, 14, 30, (int)(232 * k))); DrawIcon(t->icon, r.x + U(19), r.y + U(16), U(18), Alpha(t->c, k)); DrawTL(t->s, r.x + U(34), r.y + U(16), fs, Alpha(WHITE, k));
    }
}

/* ---- overlays: pause + result screens ---- */
static float OverlayScaleBegin(float needU) {            /* shrink an overlay to fit short (landscape) screens */
    float save = g_S, avail = g_H - g_safeT - g_safeB - 12.0f * g_S, k = Minf(1.0f, avail / (needU * g_S));
    g_S = save * k; return save;
}
static void OverlayPanel(Rectangle r) { DrawRectangle(0, 0, g_W, g_H, Rgba(0, 0, 0, 165)); RRect(Rc(r.x, r.y + U(5), r.width, r.height), U(22), Rgba(0, 0, 0, 120)); RRect(r, U(22), Hx(0x18203f)); RRect(Rc(r.x + U(14), r.y + U(2), r.width - U(28), U(3)), U(1.5f), Rgba(255, 255, 255, 50)); }
static void NewGameSame(Run *r) { StartGame(r->mode, r->diff); }

static void PauseOverlay(Run *r) {
    float w = Minf(g_W - U(40), U(320)), h = U(348); Rectangle p = Rc((g_W - w) / 2, (g_H - h) / 2, w, h); OverlayPanel(p);
    DrawTCS("PAUSED", p.x + w / 2, p.y + U(34), U(24), WHITE); float y = p.y + U(62), bw = w - U(36), bx = p.x + U(18);
    if (Btn(Rc(bx, y, bw, U(48)), "RESUME", IC_PLAY, Hx(0x22b45a), U(16))) r->paused = 0; y += U(56);
    if (Btn(Rc(bx, y, bw, U(44)), r->practice ? "RESTART" : "RESTART  (-1 try)", IC_NONE, Hx(0xf08a12), U(13.5f))) {
        r->paused = 0; if (!r->practice) { r->attemptsLeft--; if (r->attemptsLeft <= 0) { r->attemptsLeft = 0; r->state = RS_OVER; r->stateT = 0; r->score = r->level; Sfx(SFX_LOSE); SaveStore(); } else RunRetry(r); } else RunRetry(r);
    } y += U(52);
    if (Btn(Rc(bx, y, bw, U(44)), "HOW TO PLAY", IC_HELP, Hx(0x22a58a), U(13.5f))) { g_infoBack = SC_GAME; Go(SC_INFO); } y += U(52);
    float hw = (bw - U(10)) / 2;
    if (Btn(Rc(bx, y, hw, U(40)), g_save.musicVol ? "MUSIC ON" : "MUSIC OFF", IC_NONE, g_save.musicVol ? Hx(0x3b82f6) : Hx(0x55607a), U(11.5f))) { g_save.musicVol = g_save.musicVol ? 0 : 6; SaveStore(); }
    if (Btn(Rc(bx + hw + U(10), y, hw, U(40)), g_save.sfxVol ? "SOUND ON" : "SOUND OFF", IC_NONE, g_save.sfxVol ? Hx(0x3b82f6) : Hx(0x55607a), U(11.5f))) { g_save.sfxVol = g_save.sfxVol ? 0 : 8; SaveStore(); } y += U(50);
    if (Btn(Rc(bx, y, bw, U(44)), "QUIT TO MENU", IC_HOME, Hx(0xc0392b), U(13.5f))) { SaveStore(); Go(SC_MENU); }
}
static void StarsRow(float cx, float cy, float size, int stars, float t) {
    for (int i = 0; i < 3; i++) {
        float appear = 0.35f + i * 0.3f, k = i < stars ? EaseOutBack((t - appear) / 0.35f) : 1.0f; float x = cx + (i - 1) * size * 1.15f, y = cy - (i == 1 ? size * 0.14f : 0);
        if (i < stars) { if (t >= appear) { Glow(x, y, size * 1.2f * k, Rgba(255, 210, 60, 150)); DrawIcon(IC_STAR, x, y, size * k, Hx(0xffd23f)); } }
        else DrawIcon(IC_STAR, x, y, size * 0.9f, Rgba(255, 255, 255, t > 0.5f ? 45 : 0));
    }
}
static void ResultOverlay(Run *r) {
    char b[96]; int won = r->state == RS_WON; float t = r->stateT - (won ? 0.6f : 0.4f);
    float w = Minf(g_W - U(28), U(360)), h = won ? U(430) : U(330); Rectangle p = Rc((g_W - w) / 2, (g_H - h) / 2, w, h); OverlayPanel(p); float cx = p.x + w / 2, bx = p.x + U(18), bw = w - U(36);
    if (won) {
        if (t < 0.1f) g_starSnd = 0;
        int shown = Mini(r->stars, (t > 0.35f) + (t > 0.65f) + (t > 0.95f)); if (shown > g_starSnd) { g_starSnd = shown; SfxPitch(SFX_STAR, 1.0f + 0.22f * (shown - 1)); }
        snprintf(b, sizeof(b), r->mode == M_ENDLESS ? "LEVEL %d CLEARED!" : "MAZE CLEARED!", r->level); DrawTCS(b, cx, p.y + U(34), U(24), Hx(0xffd23f));
        if (r->mode != M_ENDLESS && !r->practice) StarsRow(cx, p.y + U(88), U(46), r->stars, t);
        float y = p.y + (r->mode != M_ENDLESS && !r->practice ? U(132) : U(76)); float k = Clampf((t - 0.3f) / 0.4f, 0, 1);
        snprintf(b, sizeof(b), "TIME  %s", TimeStr(r->usedTime)); DrawTLS(b, bx + U(6), y, U(15), Alpha(WHITE, k)); snprintf(b, sizeof(b), "MOVES  %d  (best possible %d)", r->moves, r->mz.par); DrawTL(b, bx + U(6), y + U(24), U(12.5f), Alpha(Rgba(235, 240, 252, 230), k));
        if (r->practice) { DrawTL("Practice - no rewards. Try a real game!", bx + U(6), y + U(56), U(12.5f), Hx(0xffd9a0)); }
        else {
            DrawIcon(IC_COIN, bx + U(14), y + U(56), U(20), Hx(0xffd23f)); snprintf(b, sizeof(b), "+%d coins", r->coinGain + r->bonusCoins + (r->doubled ? r->coinGain : 0)); DrawTL(b, bx + U(30), y + U(56), U(15), Alpha(Hx(0xffd23f), k));
            DrawIcon(IC_STAR, bx + U(14), y + U(84), U(20), Hx(0x38bdf8)); snprintf(b, sizeof(b), "+%d XP", r->xpGain); DrawTL(b, bx + U(30), y + U(84), U(15), Alpha(Hx(0x38bdf8), k));
            float xk = Clampf((float)g_save.xp / XpNeeded(g_save.level), 0, 1); RRect(Rc(bx + U(110), y + U(78), bw - U(116), U(12)), U(6), Rgba(255, 255, 255, 40)); RRect(Rc(bx + U(110), y + U(78), Maxf(U(12), (bw - U(116)) * xk * k), U(12)), U(6), Hx(0x38bdf8));
            snprintf(b, sizeof(b), "LV %d", g_save.level); DrawTR(b, bx + bw, y + U(70), U(10), Rgba(235, 240, 252, 220));
            if (r->leveled) DrawTCS("LEVEL UP!", cx, y + U(112), U(17), Hx(0x7df9ff));
            else if (r->mode == M_DAILY && r->dailyNew) { snprintf(b, sizeof(b), "DAILY STREAK %d!  +%d bonus coins", r->dailyStreakNow, r->bonusCoins); DrawTC(b, cx, y + U(112), U(12.5f), Hx(0xffb02e)); }
            else if (r->rank == 0) DrawTCS("NEW PERSONAL BEST!", cx, y + U(112), U(15), Hx(0xffe066));
            else if (r->rank > 0) { snprintf(b, sizeof(b), "Top %d time!", r->rank + 1); DrawTC(b, cx, y + U(112), U(13), Hx(0xffe066)); }
        }
        float by = p.y + h - U(62); int canAd = !r->practice && !r->doubled && Ads_RewardedReady() && r->coinGain > 0;
        if (canAd && Btn(Rc(bx, by - U(52), bw, U(42)), "WATCH VIDEO: DOUBLE COINS", IC_COIN, Hx(0xf08a12), U(12.5f))) Ads_ShowRewarded(REWARD_DOUBLE);
        if (r->mode == M_DAILY) { if (Btn(Rc(bx, by, bw, U(46)), "BACK TO MENU", IC_HOME, Hx(0x22b45a), U(15))) Go(SC_MENU); }
        else {
            float mw = bw * 0.36f;
            if (Btn(Rc(bx, by, mw, U(46)), "MENU", IC_HOME, Hx(0x55607a), U(13))) Go(SC_MENU);
            if (Btn(Rc(bx + mw + U(8), by, bw - mw - U(8), U(46)), r->mode == M_ENDLESS ? "NEXT LEVEL" : "NEXT MAZE", IC_PLAY, Hx(0x22b45a), U(15))) { if (r->mode == M_ENDLESS) { RunNextEndless(r); g_scr = SC_LOADING; g_loading = 0; g_navPending = 0; g_fadePhase = 0; g_fade = 0; } else NewGameSame(r); }
        }
    } else {
        int over = r->state == RS_OVER; DrawTCS(over ? "GAME OVER" : "TIME'S UP!", cx, p.y + U(36), U(26), over ? Hx(0xff6f6f) : Hx(0xffb02e));
        if (!over) { snprintf(b, sizeof(b), "Tries left: %d", r->attemptsLeft); DrawTC(b, cx, p.y + U(72), U(14), WHITE); for (int i = 0; i < r->attemptsMax; i++) DrawIcon(IC_HEART, cx + (i - (r->attemptsMax - 1) / 2.0f) * U(24), p.y + U(98), U(20), i < r->attemptsLeft ? Hx(0xff5a7a) : Rgba(255, 255, 255, 50)); }
        else if (r->mode == M_ENDLESS) { snprintf(b, sizeof(b), r->level - 1 == 1 ? "You cleared %d level" : "You cleared %d levels", r->level - 1); DrawTC(b, cx, p.y + U(80), U(16), Hx(0xffd23f)); snprintf(b, sizeof(b), "Best run: %d levels", g_save.endlessBest); DrawTC(b, cx, p.y + U(104), U(12.5f), Rgba(235, 240, 252, 220)); }
        else DrawTC("You ran out of tries.", cx, p.y + U(84), U(14), WHITE);
        snprintf(b, sizeof(b), "Coins kept: %d", r->coins); DrawTC(b, cx, p.y + U(128), U(13), Hx(0xffd23f));
        float y = p.y + U(152);
        if (!over) {
            if (Btn(Rc(bx, y, bw, U(46)), "TRY AGAIN", IC_PLAY, Hx(0x22b45a), U(16))) RunRetry(r); y += U(54);
            if (r->hasCp) { if (Btn(Rc(bx, y, bw, U(42)), "CONTINUE FROM CHECKPOINT", IC_FLAG, Hx(0x2f9f6a), U(12.5f))) RunResume(r); y += U(50); }
        } else {
            if (Btn(Rc(bx, y, bw, U(46)), "NEW GAME", IC_PLAY, Hx(0x22b45a), U(16))) NewGameSame(r); y += U(54);
            if (Ads_RewardedReady()) { if (Btn(Rc(bx, y, bw, U(42)), "WATCH VIDEO: +1 TRY", IC_HEART, Hx(0xf08a12), U(12.5f))) Ads_ShowRewarded(REWARD_ATTEMPT); y += U(50); }
        }
        if (Btn(Rc(bx, y, bw, U(42)), "MENU", IC_HOME, Hx(0x55607a), U(13))) Go(SC_MENU);
    }
}

static void ScreenFx(void) {                                    /* confetti etc. that falls over everything */
    for (int i = 0; i < g_np; i++) {
        const Particle *p = &g_p[i]; if (p->space != 1) continue; float k = Clampf(p->life / 0.6f, 0, 1);
        if (p->kind == PK_CONF) DrawRectanglePro(Rc(p->x, p->y, p->size * 1.6f, p->size), V2(p->size * 0.8f, p->size * 0.5f), p->rot, Alpha(p->c, k));
        else Circ(p->x, p->y, p->size, Alpha(p->c, k));
    }
}

static void ScrGame(void) {
    Run *r = &g_run; const Theme *T = &THEMES[r->theme];
    if (!IsWindowFocused() && r->state == RS_PLAY) r->paused = 1;
    GameLayoutCompute(r); GatherPointers();
    int overlay = r->paused || r->state != RS_PLAY, blocked = g_dlg || g_ad.active;
    ZoomInput(r, !overlay && !blocked && g_inputLock <= 0);
    if (!blocked) RunUpdate(r, g_dt);
    ViewSetup(r, GL.view, g_dt);
    DrawWorld(r, T); DrawHintPath(r); DrawPlayerWorld(r, PlayerColor(g_save.selColor, g_t)); DrawWorldFx(r); DrawFogOverlay(r, T); DrawAmbient(r->theme, 0.7f);
    int prevOn = g_uiOn; if (overlay) g_uiOn = 0;
    DrawHud(r); DrawDpad(); DrawActions(r); DrawZoomButtons(r); DrawLocator(r); DrawClues(r);
    if (!overlay && !blocked && g_inputLock <= 0) { int d = PollMove(r); if (d >= 0 && !RunBusy(r)) { RunMove(r, d); g_pendDir = -1; } } else { g_holdDir = -1; g_pendDir = -1; g_swipeOn = 0; }
    g_uiOn = prevOn;
    int hsv = g_H; g_H -= (int)g_bannerH;                                   /* overlays are centred above the banner strip */
    if (r->paused && r->state == RS_PLAY && !blocked) { float sv = OverlayScaleBegin(356); PauseOverlay(r); g_S = sv; }
    else if (r->state != RS_PLAY && r->stateT > (r->state == RS_WON ? 0.6f : 0.4f) && !blocked) { float sv = OverlayScaleBegin(r->state == RS_WON ? 440 : 340); ResultOverlay(r); g_S = sv; }
    g_H = hsv;
    int ov = r->paused || (r->state != RS_PLAY && r->stateT > 0.3f);
    g_toastLeft = ov && g_land;
    ToastsDraw(ov ? (g_land ? g_safeT + U(56) : g_safeT + U(4)) : GL.view.y + U(10) + (r->showClues ? U(96) : 0));
    g_toastLeft = 0;
}

/* ---------- LOADING ---------- */
static void ScrLoading(void) {
    float cx = g_W / 2.0f, cy = g_H / 2.0f; DrawLogo(Rc(cx - U(60), cy - U(150), U(120), U(120)));
    Arc(cx, cy + U(20), U(22), U(28), g_t * 300, g_t * 300 + 250, Hx(0x38bdf8)); DrawTCS("BUILDING YOUR MAZE...", cx, cy + U(70), U(16), WHITE);
    DrawTC("Checking that it can always be finished", cx, cy + U(94), U(11), Rgba(235, 240, 252, 180));
}

/* =====================================================================
   === 14. THE FRAME LOOP + main()
   ===================================================================== */
static void GameFrame(void) {
    g_hideBannerNow = (g_scr == SC_GAME);                        /* free the banner strip for the maze while actually playing */
    LayoutUpdate(); g_dt = Minf(GetFrameTime(), 0.05f); g_t += g_dt; UiBegin();
    FxUpdate(g_dt); FTUpdate(g_dt); ToastUpdate(g_dt); g_shake *= expf(-g_dt * 9.0f); if (g_shake < 0.05f) g_shake = 0;
    if (g_scr == SC_LOADING && g_loading > 0) g_loading--;
    if (g_scr == SC_LOADING && g_loading <= 0 && g_req.pending) { g_req.pending = 0; RunBegin(g_req.mode, g_req.diff, g_req.theme, g_req.fog); g_genWait = 1; }
    if (g_genWait && GenFinished()) { GenApply(&g_run); g_genWait = 0; g_scr = SC_GAME; g_inputLock = 0.3f; }
    int inGame = g_scr == SC_GAME;
    int theme = inGame ? g_run.theme : ((g_scr == SC_LOADING && g_musicTheme >= 0) ? g_musicTheme : MenuTheme());   /* keep the current tune while loading */
    AmbUpdate(g_dt, theme); MusicUpdate(theme, IsWindowFocused());  /* also stops the music the instant the app is sent to the background */
    int back = IsKeyPressed(KEY_BACK) || IsKeyPressed(KEY_ESCAPE);
    if (back && g_dlg) { g_dlg = 0; back = 0; }
    if (back && !g_ad.active && !g_navPending) {
        if (g_scr == SC_GAME) { if (g_run.state == RS_PLAY) { g_run.paused = !g_run.paused; if (g_run.paused) SaveStore(); } else Go(SC_MENU); }
        else if (g_scr == SC_INFO) Go(g_infoBack); else if (g_scr != SC_MENU && g_scr != SC_LOADING) Go(SC_MENU);
    }
    BeginDrawing(); ClearBackground(BLACK); DrawBackground(theme);
    if (!inGame) DrawAmbient(theme, 0.9f);
    g_uiOn = !g_dlg && !g_ad.active;
    switch (g_scr) {
        case SC_MENU: ScrMenu(); break;         case SC_DIFF: ScrDiff(); break;          case SC_GAME: ScrGame(); break;
        case SC_SHOP: ScrShop(); break;         case SC_RECORDS: ScrRecords(); break;    case SC_TROPHY: ScrTrophy(); break;
        case SC_SETTINGS: ScrSettings(); break; case SC_INFO: ScrInfo(); break;         case SC_LOADING: ScrLoading(); break;
    }
    if (g_scr != SC_GAME) ToastsDraw(g_safeT + U(62));
    DrawBanner(); ScreenFx(); DialogDraw(); DrawAdOverlay();
    if (g_fadePhase) DrawRectangle(0, 0, g_W, g_H, Rgba(0, 0, 0, (int)(g_fade * 215)));
    EndDrawing(); UiEnd();
    if (g_fadePhase == 1) { g_fade += g_dt / 0.09f; if (g_fade >= 1) { g_fade = 1; g_scr = g_scrNext; g_fadePhase = 2; if (g_scr == SC_MENU) SaveStore(); } }
    else if (g_fadePhase == 2) { g_fade -= g_dt / 0.11f; if (g_fade <= 0) { g_fade = 0; g_fadePhase = 0; g_navPending = 0; } }
}

#if WW_ANDROID
/* Android tells us when the app goes to the background. raylib stops running frames then (the loop sleeps inside
   the event poll), so the music has to be silenced RIGHT HERE, in the lifecycle callback, not in the frame loop. */
static void (*g_origCmd)(struct android_app *, int32_t);
static void WWAppCmd(struct android_app *app, int32_t cmd) {
    switch (cmd) {
        case APP_CMD_PAUSE:      SaveStore(); AudioBackground(1); break;      /* progress is saved in case Android closes us later */
        case APP_CMD_STOP: case APP_CMD_LOST_FOCUS: case APP_CMD_TERM_WINDOW: AudioBackground(1); break;
        case APP_CMD_RESUME: case APP_CMD_GAINED_FOCUS: case APP_CMD_INIT_WINDOW: AudioBackground(0); break;
        default: break;
    }
    if (g_origCmd) g_origCmd(app, cmd);
}
#endif

int main(void) {
    WW_LOG("WW: WallWalker starting");
    /* Android can call main() again inside the same process (e.g. after the system closed the window). Everything that
       holds a GPU or audio handle from an earlier run is dead by then, so forget it before starting again. */
    g_fontOK = 0; g_logoOK = 0; g_audioOK = 0; g_musicTheme = -1; g_bg = 0; g_genWait = 0;
    memset(g_sfx, 0, sizeof(g_sfx)); memset(&g_music, 0, sizeof(g_music));
    g_scr = SC_MENU; g_scrNext = SC_MENU; g_navPending = 0; g_fadePhase = 0; g_fade = 0; g_dlg = 0; g_ad.active = 0; g_loading = 0; g_req.pending = 0;
    unsigned int flags = FLAG_VSYNC_HINT;
#if !WW_ANDROID
    flags |= FLAG_MSAA_4X_HINT | FLAG_WINDOW_RESIZABLE;     /* NOT on Android: asking for MSAA there makes some phones refuse to start the window */
#endif
    SetConfigFlags(flags);
    InitWindow(WW_ANDROID ? 0 : 960, WW_ANDROID ? 0 : 480, "WallWalker");        /* on Android the size argument is ignored: full screen */
    if (!IsWindowReady()) { WW_LOG("WW: ERROR - the window could not be opened"); return 1; }
    WW_LOG("WW: window open %dx%d", GetScreenWidth(), GetScreenHeight());
#if !WW_ANDROID
    SetWindowMinSize(480, 320);
#endif
    SetExitKey(KEY_NULL); SetTargetFPS(60);
#if WW_ANDROID
    { struct android_app *app = WWApp(); if (app) { g_origCmd = app->onAppCmd; app->onAppCmd = WWAppCmd; } else WW_LOG("WW: native app handle not found - background-music hook skipped"); }
#endif
    RngSeed(&g_fx, (uint64_t)time(NULL)); SaveLoad(); WW_LOG("WW: save loaded");
    AssetsLoad(); WW_LOG("WW: assets loaded (font %d, logo %d)", g_fontOK, g_logoOK);
    AudioInit(); WW_LOG("WW: audio %s", g_audioOK ? "ready" : "not available");
    if (!g_save.seenHelp) { g_save.seenHelp = 1; SaveStore(); g_infoBack = SC_MENU; g_scr = SC_INFO; }     /* first launch: show how to play */
    WW_LOG("WW: entering the main loop");
    while (!WindowShouldClose()) GameFrame();
    WW_LOG("WW: leaving");
    SaveStore(); CloseWindow();
    return 0;
}
