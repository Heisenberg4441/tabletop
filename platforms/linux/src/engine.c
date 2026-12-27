#include "engine.h"
#include "table.h"
#include <glib/gstdio.h>
#include <signal.h>

static GSubprocess *process;
static GDataInputStream *output;

char *asset_path(const char *folder, const char *file) {
    g_autofree char *exe = g_file_read_link("/proc/self/exe", NULL);
    g_autofree char *base = exe ? g_path_get_dirname(exe) : g_get_current_dir();
    return g_build_filename(base, folder, file, NULL);
}

int engine_start(void) {
    signal(SIGPIPE, SIG_IGN);
    const char *configured = g_getenv("TABLETOP_ENGINE");
    g_autofree char *local = asset_path("engine", "Tabletop");
    const char *executable = configured && *configured ? configured : local;
    g_autoptr(GError) error = NULL;
    process = g_subprocess_new(G_SUBPROCESS_FLAGS_STDIN_PIPE | G_SUBPROCESS_FLAGS_STDOUT_PIPE, &error,
                               executable, NULL);
    if (!process) {
        g_warning("Cannot start engine at %s: %s", executable, error->message);
        return 0;
    }
    output = g_data_input_stream_new(g_subprocess_get_stdout_pipe(process));
    return 1;
}

void engine_cancel(void) {
    if (process)
        g_subprocess_force_exit(process);
}

void engine_stop(void) {
    engine_cancel();
    g_clear_object(&output);
    g_clear_object(&process);
}

static char *save_path(const char *game) {
    return g_build_filename(g_get_user_data_dir(), "tabletop", game, "state.json", NULL);
}

static void merge_member(JsonObject *parameters, const gchar *key, JsonNode *value, gpointer request) {
    json_object_set_member(request, key, json_node_copy(value));
}

JsonObject *engine_call(const char *game, const char *action, JsonObject *parameters) {
    if (!process)
        return NULL;
    g_autoptr(JsonNode) root = json_node_new(JSON_NODE_OBJECT);
    JsonObject *request = json_object_new();
    json_node_take_object(root, request);
    json_object_set_string_member(request, "game", game);
    json_object_set_string_member(request, "action", action);
    json_object_set_boolean_member(request, "saveAsText", TRUE);
    if (parameters)
        json_object_foreach_member(parameters, merge_member, request);
    g_autofree char *line = json_to_string(root, FALSE);
    GOutputStream *input = g_subprocess_get_stdin_pipe(process);
    if (!g_output_stream_write_all(input, line, strlen(line), NULL, NULL, NULL) ||
        !g_output_stream_write_all(input, "\n", 1, NULL, NULL, NULL) ||
        !g_output_stream_flush(input, NULL, NULL))
        return NULL;
    g_autofree char *answer = g_data_input_stream_read_line(output, NULL, NULL, NULL);
    if (!answer)
        return NULL;
    g_autoptr(JsonParser) parser = json_parser_new();
    if (!json_parser_load_from_data(parser, answer, -1, NULL))
        return NULL;
    JsonObject *response = json_node_get_object(json_parser_get_root(parser));
    if (!response || !json_object_get_boolean_member(response, "ok"))
        return NULL;
    if (strcmp(action, "state") && strcmp(action, "restore")) {
        g_autofree char *file = save_path(game);
        g_autofree char *dir = g_path_get_dirname(file);
        const char *text = json_object_get_string_member(response, "saved");
        if (g_mkdir_with_parents(dir, 0700) ||
            !g_file_set_contents_full(file, text, -1, G_FILE_SET_CONTENTS_CONSISTENT, 0600, NULL))
            json_object_set_boolean_member(response, "saveFailed", TRUE);
    }
    return json_object_ref(response);
}

JsonObject *engine_restore(const char *game) {
    g_autofree char *file = save_path(game);
    g_autofree char *text = NULL;
    if (g_file_get_contents(file, &text, NULL, NULL)) {
        g_autoptr(JsonObject) params = json_object_new();
        json_object_set_string_member(params, "saved", text);
        JsonObject *result = engine_call(game, "restore", params);
        if (result)
            return result;
        g_autofree char *backup = g_strdup_printf("%s.%" G_GINT64_FORMAT ".bak", file, g_get_real_time());
        if (g_rename(file, backup))
            return NULL;
    } else if (g_file_test(file, G_FILE_TEST_EXISTS))
        return NULL;
    return engine_call(game, "new", NULL);
}
