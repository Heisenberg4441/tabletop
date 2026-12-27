#pragma once
#include <cairo.h>
#ifdef __cplusplus
extern "C" {
#endif

enum { GAME_COUNT = 5, ACTION_LIMIT = 12 };
typedef struct {
    const char *name, *title, *description;
    const char *variants[5];
    const char *settings[5];
} Game;
extern const Game games[GAME_COUNT];

typedef struct {
    char label[64], action[32];
    int amount;
} Action;
typedef struct {
    const Game *game;
    char status[256];
    Action actions[ACTION_LIMIT];
    int count, minimum, maximum, value;
    int busy, replay, error;
} Table;
extern Table table;
char *asset_path(const char *folder, const char *file);
int table_init(void);
void table_stop(void);
void table_open(int index);
void table_leave(void);
void table_new(int choice);
void table_act(int index);
void table_command(const char *action);
void table_set_animations_enabled(int enabled);
int table_animating(void);
void table_click(double x, double y, double width, double height, int secondary);
int table_motion(double x, double y, double width, double height);
void table_draw(cairo_t *cr, double width, double height);
enum { IDLE, REPAINT, REFRESH };
int table_tick(void);
#ifdef __cplusplus
}
#endif
