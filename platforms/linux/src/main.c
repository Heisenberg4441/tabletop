#include <adwaita.h>
#include "table.h"

static GtkWidget *canvas, *actions, *library, *play, *back, *new_game, *heading, *stack;
static GtkWindow *window;
static gboolean smoke;
static int visited;
static guint frame_timer, smoke_timer;

static void draw(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer data) { table_draw(cr, w, h); }

static void click(GtkGestureClick *gesture, int count, double x, double y, gpointer data) {
    guint button = gtk_gesture_single_get_current_button(GTK_GESTURE_SINGLE(gesture));
    table_click(x, y, gtk_widget_get_width(canvas), gtk_widget_get_height(canvas),
                button == GDK_BUTTON_SECONDARY);
    gtk_widget_queue_draw(canvas);
}

static void motion(GtkEventControllerMotion *controller, double x, double y, gpointer data) {
    if (table_motion(x, y, gtk_widget_get_width(canvas), gtk_widget_get_height(canvas)))
        gtk_widget_queue_draw(canvas);
}

static void act(GtkButton *button, gpointer data) { table_act(GPOINTER_TO_INT(data)); }

static void change_value(GtkRange *range, gpointer data) { table.value = (int)gtk_range_get_value(range); }

static void refresh(void) {
    GtkWidget *child;
    while ((child = gtk_widget_get_first_child(actions)))
        gtk_box_remove(GTK_BOX(actions), child);
    adw_window_title_set_subtitle(ADW_WINDOW_TITLE(heading), table.status);
    if (table.maximum > table.minimum) {
        GtkWidget *scale =
            gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, table.minimum, table.maximum, 1);
        gtk_scale_set_draw_value(GTK_SCALE(scale), TRUE);
        gtk_scale_set_value_pos(GTK_SCALE(scale), GTK_POS_RIGHT);
        gtk_range_set_value(GTK_RANGE(scale), table.value);
        gtk_widget_set_size_request(scale, 180, -1);
        gtk_widget_set_tooltip_text(scale, table.game == &games[0] ? "Shot power" : "Total bet");
        g_signal_connect(scale, "value-changed", G_CALLBACK(change_value), NULL);
        gtk_box_append(GTK_BOX(actions), scale);
    }
    for (int i = 0; i < table.count; i++) {
        const Action *action = &table.actions[i];
        GtkWidget *button = gtk_button_new_with_label(action->label);
        if (!strcmp(action->action, "deal") || !strcmp(action->action, "pool_shoot") ||
            !strcmp(action->action, "startHand"))
            gtk_widget_add_css_class(button, "suggested-action");
        g_signal_connect(button, "clicked", G_CALLBACK(act), GINT_TO_POINTER(i));
        gtk_box_append(GTK_BOX(actions), button);
    }
}

static void variant(GtkButton *button, gpointer data) {
    gtk_menu_button_popdown(GTK_MENU_BUTTON(new_game));
    table_new(GPOINTER_TO_INT(data));
}

static void open_game(GtkButton *button, gpointer data) {
    if (table.busy)
        return;
    int index = GPOINTER_TO_INT(data);
    table_open(index);
    adw_window_title_set_title(ADW_WINDOW_TITLE(heading), table.game->title);
    GtkWidget *popover = gtk_popover_new();
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    for (int i = 0; table.game->variants[i]; i++) {
        GtkWidget *choice = gtk_button_new_with_label(table.game->variants[i]);
        gtk_widget_add_css_class(choice, "flat");
        g_signal_connect(choice, "clicked", G_CALLBACK(variant), GINT_TO_POINTER(i));
        gtk_box_append(GTK_BOX(box), choice);
    }
    gtk_popover_set_child(GTK_POPOVER(popover), box);
    gtk_menu_button_set_popover(GTK_MENU_BUTTON(new_game), popover);
    gtk_widget_set_visible(back, TRUE);
    gtk_widget_set_visible(new_game, TRUE);
    gtk_stack_set_visible_child(GTK_STACK(stack), play);
    refresh();
    gtk_widget_queue_draw(canvas);
}

static void home(GtkButton *button, gpointer data) {
    table_leave();
    gtk_stack_set_visible_child(GTK_STACK(stack), library);
    gtk_widget_set_visible(back, FALSE);
    gtk_widget_set_visible(new_game, FALSE);
    adw_window_title_set_title(ADW_WINDOW_TITLE(heading), "Tabletop");
    adw_window_title_set_subtitle(ADW_WINDOW_TITLE(heading), "");
}

static gboolean tick(GtkWidget *widget, GdkFrameClock *clock, gpointer data) {
    gboolean enabled = TRUE;
    g_object_get(gtk_settings_get_default(), "gtk-enable-animations", &enabled, NULL);
    table_set_animations_enabled(enabled && !g_getenv("TABLETOP_REDUCE_MOTION"));
    int event = table_tick();
    gtk_widget_set_sensitive(library, !table.busy);
    gtk_widget_set_sensitive(actions, !table.busy);
    gtk_widget_set_sensitive(new_game, !table.busy && !table.replay);
    if (event == REFRESH && table.game)
        refresh();
    if (event != IDLE)
        gtk_widget_queue_draw(canvas);
    return G_SOURCE_CONTINUE;
}

static gboolean key_pressed(GtkEventControllerKey *controller, guint keyval, guint keycode,
                            GdkModifierType state, gpointer data) {
    if (!(state & GDK_CONTROL_MASK))
        return FALSE;
    const char *command = NULL;
    if (keyval == GDK_KEY_z)
        command = state & GDK_SHIFT_MASK ? "redo" : "undo";
    else if (keyval == GDK_KEY_y)
        command = "redo";
    else if (keyval == GDK_KEY_h)
        command = "hint";
    else if (keyval == GDK_KEY_e)
        command = "autoFinish";
    else if (keyval >= GDK_KEY_1 && keyval <= GDK_KEY_5) {
        open_game(NULL, GINT_TO_POINTER(keyval - GDK_KEY_1));
        return TRUE;
    } else if (keyval == GDK_KEY_n && table.game) {
        gtk_menu_button_popup(GTK_MENU_BUTTON(new_game));
        return TRUE;
    }
    if (!command)
        return FALSE;
    table_command(command);
    gtk_widget_queue_draw(canvas);
    return TRUE;
}

static gboolean close_window(GtkWindow *sender, gpointer data) {
    // A close and a frame can be ready in the same main-loop iteration.
    if (frame_timer) {
        gtk_widget_remove_tick_callback(GTK_WIDGET(window), frame_timer);
        frame_timer = 0;
    }
    g_clear_handle_id(&smoke_timer, g_source_remove);
    return FALSE;
}

static gboolean smoke_next(gpointer data) {
    if (table.busy || table_animating())
        return G_SOURCE_CONTINUE;
    if (table.error)
        g_error("Engine failed for %s", table.game->name);
    if (visited == GAME_COUNT) {
        smoke_timer = 0;
        gtk_window_close(window);
        return G_SOURCE_REMOVE;
    }
    home(NULL, NULL);
    open_game(NULL, GINT_TO_POINTER(visited++));
    return G_SOURCE_CONTINUE;
}

static GtkWidget *make_library(void) {
    GtkWidget *scroll = gtk_scrolled_window_new();
    GtkWidget *flow = gtk_flow_box_new();
    gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(flow), GTK_SELECTION_NONE);
    gtk_flow_box_set_homogeneous(GTK_FLOW_BOX(flow), TRUE);
    gtk_flow_box_set_column_spacing(GTK_FLOW_BOX(flow), 16);
    gtk_flow_box_set_row_spacing(GTK_FLOW_BOX(flow), 16);
    gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(flow), 3);
    gtk_widget_set_valign(flow, GTK_ALIGN_CENTER);
    gtk_widget_set_margin_top(flow, 24);
    gtk_widget_set_margin_bottom(flow, 24);
    gtk_widget_set_margin_start(flow, 24);
    gtk_widget_set_margin_end(flow, 24);
    for (int i = 0; i < GAME_COUNT; i++) {
        GtkWidget *tile = gtk_button_new();
        gtk_widget_add_css_class(tile, "card");
        gtk_widget_add_css_class(tile, "game-tile");
        GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
        g_autofree char *file = g_strconcat(games[i].name, ".png", NULL);
        g_autofree char *path = asset_path("covers", file);
        // Use the display size as the natural size, otherwise GtkFlowBox
        // reserves the full 768-pixel original and lays out one column.
        g_autoptr(GdkPixbuf) preview = gdk_pixbuf_new_from_file_at_scale(path, 256, 160, TRUE, NULL);
        GtkWidget *art = gtk_picture_new_for_pixbuf(preview);
        if (smoke && !gtk_picture_get_paintable(GTK_PICTURE(art)))
            g_error("Missing %s", path);
        gtk_widget_set_size_request(art, 245, 150);
        gtk_widget_set_vexpand(art, TRUE);
        gtk_box_append(GTK_BOX(box), art);
        GtkWidget *title = gtk_label_new(games[i].title);
        gtk_widget_add_css_class(title, "title-2");
        gtk_box_append(GTK_BOX(box), title);
        GtkWidget *subtitle = gtk_label_new(games[i].description);
        gtk_widget_add_css_class(subtitle, "dim-label");
        gtk_label_set_wrap(GTK_LABEL(subtitle), TRUE);
        gtk_box_append(GTK_BOX(box), subtitle);
        gtk_button_set_child(GTK_BUTTON(tile), box);
        g_signal_connect(tile, "clicked", G_CALLBACK(open_game), GINT_TO_POINTER(i));
        gtk_flow_box_insert(GTK_FLOW_BOX(flow), tile, -1);
    }
    GtkWidget *clamp = adw_clamp_new();
    adw_clamp_set_maximum_size(ADW_CLAMP(clamp), 1140);
    adw_clamp_set_tightening_threshold(ADW_CLAMP(clamp), 1100);
    adw_clamp_set_child(ADW_CLAMP(clamp), flow);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), clamp);
    return scroll;
}

static void activate(AdwApplication *app, gpointer data) {
    if (window) {
        gtk_window_present(window);
        return;
    }
    window = GTK_WINDOW(adw_application_window_new(GTK_APPLICATION(app)));
    gtk_window_set_default_size(window, 1120, 760);
    gtk_window_set_title(window, "Tabletop");
    g_autoptr(GtkCssProvider) css = gtk_css_provider_new();
    gtk_css_provider_load_from_data(css,
                                    ".game-tile {padding: 10px 10px 18px;} .game-tile:hover "
                                    "{background-color:alpha(@accent_color,0.12);}",
                                    -1);
    gtk_style_context_add_provider_for_display(gdk_display_get_default(), GTK_STYLE_PROVIDER(css),
                                               GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    GtkWidget *root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    GtkWidget *header = adw_header_bar_new();
    heading = adw_window_title_new("Tabletop", "");
    adw_header_bar_set_title_widget(ADW_HEADER_BAR(header), heading);
    gtk_box_append(GTK_BOX(root), header);
    adw_application_window_set_content(ADW_APPLICATION_WINDOW(window), root);
    if (!table_init()) {
        if (smoke)
            g_error("Unable to start engine");
        GtkWidget *error = adw_status_page_new();
        adw_status_page_set_title(ADW_STATUS_PAGE(error), "Could not start Tabletop");
        adw_status_page_set_description(ADW_STATUS_PAGE(error),
                                        "Check the engine folder or set TABLETOP_ENGINE.");
        gtk_box_append(GTK_BOX(root), error);
        gtk_window_present(window);
        return;
    }
    back = gtk_button_new_from_icon_name("go-previous-symbolic");
    gtk_widget_set_tooltip_text(back, "Game library");
    g_signal_connect(back, "clicked", G_CALLBACK(home), NULL);
    new_game = gtk_menu_button_new();
    gtk_menu_button_set_label(GTK_MENU_BUTTON(new_game), "New game");
    adw_header_bar_pack_start(ADW_HEADER_BAR(header), back);
    adw_header_bar_pack_end(ADW_HEADER_BAR(header), new_game);
    stack = gtk_stack_new();
    gtk_stack_set_hhomogeneous(GTK_STACK(stack), FALSE);
    gtk_stack_set_vhomogeneous(GTK_STACK(stack), FALSE);
    gtk_widget_set_vexpand(stack, TRUE);
    gtk_box_append(GTK_BOX(root), stack);
    library = make_library();
    play = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    canvas = gtk_drawing_area_new();
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(canvas), draw, NULL, NULL);
    gtk_widget_set_size_request(canvas, 320, 220);
    gtk_widget_set_vexpand(canvas, TRUE);
    GtkGesture *press = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(press), 0);
    g_signal_connect(press, "pressed", G_CALLBACK(click), NULL);
    gtk_widget_add_controller(canvas, GTK_EVENT_CONTROLLER(press));
    GtkEventController *pointer = gtk_event_controller_motion_new();
    g_signal_connect(pointer, "motion", G_CALLBACK(motion), NULL);
    gtk_widget_add_controller(canvas, pointer);
    gtk_box_append(GTK_BOX(play), canvas);
    actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_halign(actions, GTK_ALIGN_CENTER);
    gtk_widget_set_margin_top(actions, 10);
    gtk_widget_set_margin_bottom(actions, 10);
    gtk_box_append(GTK_BOX(play), actions);
    gtk_stack_add_child(GTK_STACK(stack), library);
    gtk_stack_add_child(GTK_STACK(stack), play);
    home(NULL, NULL);
    GtkEventController *keys = gtk_event_controller_key_new();
    g_signal_connect(keys, "key-pressed", G_CALLBACK(key_pressed), NULL);
    gtk_widget_add_controller(GTK_WIDGET(window), keys);
    gtk_window_present(window);
    g_signal_connect(window, "close-request", G_CALLBACK(close_window), NULL);
    frame_timer = gtk_widget_add_tick_callback(GTK_WIDGET(window), tick, NULL, NULL);
    if (smoke)
        smoke_timer = g_timeout_add(250, smoke_next, NULL);
}

int main(int argc, char **argv) {
    smoke = g_getenv("TABLETOP_SMOKE") != NULL;
    g_autoptr(AdwApplication) app = adw_application_new("com.tabletop.games", G_APPLICATION_DEFAULT_FLAGS);
    g_signal_connect(app, "activate", G_CALLBACK(activate), NULL);
    int status = g_application_run(G_APPLICATION(app), argc, argv);
    table_stop();
    return status;
}
