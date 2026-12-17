// ztpp — src/launcher_gtk.cpp: НАТИВНОЕ окно выбора ROM на Linux (GTK3), по образцу стартап-окна
// eduke32 (source/duke3d/src/startgtk.game.c). Реальные виджеты ОС: GtkWindow + GtkTreeView
// (список ROM, столбцы File/Build/Size/Status; неподдерж. билды серые) + кнопки Play/Quit/Browse
// (GtkFileChooserDialog — нативный файловый диалог) + drag&drop (uri-list) + GtkMessageDialog.
//
// ⚠⚠ НЕ ПРОВЕРЕНО СБОРКОЙ: разработка ztpp идёт на macOS, здесь нет GTK-заголовков. Код написан
// best-effort по GTK3 API — при первой сборке на Linux возможны правки. Data-слой
// (scanRoms/probeRom/makeState/saveLastRom) — общий с macOS/Windows (launcher_data.hpp).
//
// Модель eduke32: gtk_main()/gtk_main_quit() в обработчиках Play/Quit с сентинелом result, окно ДО
// инициализации SDL-окна игры. CMake добавляет файл только если найден gtk+-3.0 (иначе Linux
// остаётся на SDL-фолбэке); тогда же ставит ZTPP_GTK_LAUNCHER, и диспетчер run() выбирает runNative.

#ifdef ZTPP_GTK_LAUNCHER

#include "launcher_data.hpp"   // launcher::Entry / scanRoms / makeState / probeRom / buildLabel / saveLastRom
#include "version.hpp"
#include <gtk/gtk.h>
#include <cstdio>
#include <string>
#include <vector>

namespace {

enum { LR_RUNNING = -1, LR_QUIT = 0, LR_PLAY = 1, LR_LANGUAGE = 2 };
// Колонки GtkListStore: текст File/Build/Size/Status + цвет (грей для неподдерж.) + флаг применять-цвет.
enum { COL_FILE, COL_BUILD, COL_SIZE, COL_STATUS, COL_FG, COL_FGSET, N_COLS };

struct GtkCtx {
    std::vector<launcher::Entry>* entries = nullptr;
    launcher::AudioProfiles* profiles = nullptr;
    AudioSettings* audio = nullptr;
    GtkWidget *controls, *hardware, *sound, *music, *pcm, *volume, *pcmVolume, *voice;
    GtkWidget*    window = nullptr;
    GtkWidget*    tree   = nullptr;
    GtkListStore* store  = nullptr;
    GtkWidget*    play    = nullptr;
    GtkWidget*    levelHack = nullptr;
    GtkWidget*    detail1 = nullptr;
    GtkWidget*    detail2 = nullptr;
    int result = LR_RUNNING;
    std::string selectedPath;
};

void populate(GtkCtx* c) {
    gtk_list_store_clear(c->store);
    for (const launcher::Entry& e : *c->entries) {
        char sizebuf[32]; std::snprintf(sizebuf, sizeof(sizebuf), uiLang::tr("%.1f MB"), (double)e.size / (1024.0 * 1024.0));
        const char* fg = e.supported() ? nullptr : "#888888";
        switch (launcher::buildTextTone(e)) {
            case launcher::TextTone::Green:  fg = "#33B84D"; break;
            case launcher::TextTone::Yellow: fg = "#D9A91C"; break;
            case launcher::TextTone::Red:    fg = "#E64038"; break;
            default: break;
        }
        GtkTreeIter it;
        gtk_list_store_append(c->store, &it);
        gtk_list_store_set(c->store, &it,
            COL_FILE,   e.file.c_str(),
            COL_BUILD,  launcher::buildLabel(e),
            COL_SIZE,   sizebuf,
            COL_STATUS, launcher::buildStatus(e),
            COL_FG,     fg,
            COL_FGSET,  fg ? TRUE : FALSE,
            -1);
    }
}

int selectedIndex(GtkCtx* c) {
    GtkTreeSelection* sel = gtk_tree_view_get_selection(GTK_TREE_VIEW(c->tree));
    GtkTreeModel* model; GtkTreeIter it;
    if (!gtk_tree_selection_get_selected(sel, &model, &it)) return -1;
    GtkTreePath* path = gtk_tree_model_get_path(model, &it);
    int idx = gtk_tree_path_get_indices(path)[0];
    gtk_tree_path_free(path);
    return idx;
}

void selectRow(GtkCtx* c, int i) {
    if (i < 0 || i >= (int)c->entries->size()) return;
    GtkTreeIter it;
    if (gtk_tree_model_iter_nth_child(GTK_TREE_MODEL(c->store), &it, nullptr, i)) {
        GtkTreeSelection* sel = gtk_tree_view_get_selection(GTK_TREE_VIEW(c->tree));
        gtk_tree_selection_select_iter(sel, &it);
        GtkTreePath* path = gtk_tree_model_get_path(GTK_TREE_MODEL(c->store), &it);
        gtk_tree_view_scroll_to_cell(GTK_TREE_VIEW(c->tree), path, nullptr, FALSE, 0, 0);
        gtk_tree_path_free(path);
    }
}

void audioChanged(GtkWidget* sender, gpointer data) {
    auto* c = static_cast<GtkCtx*>(data);
    if (!c->audio) return;
    auto& a = *c->audio;
    if (sender == c->hardware) a.dual = gtk_combo_box_get_active(GTK_COMBO_BOX(sender)) == 1;
    if (sender == c->sound) a.sound = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(sender));
    if (sender == c->pcm) a.pcm = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(sender));
    if (sender == c->music) a.music = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(sender));
    if (sender == c->volume) a.volume = gtk_range_get_value(GTK_RANGE(sender)) / 100;
    if (sender == c->pcmVolume) a.pcmVolume = gtk_range_get_value(GTK_RANGE(sender)) / 100;
    if (sender == c->voice) a.voice = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(sender));
}

void showAudio(GtkCtx* c, AudioSettings* values) {
    c->audio = nullptr; // setting widget values emits change notifications
    gtk_widget_set_sensitive(c->controls, values != nullptr);
    const auto a = values ? *values : AudioSettings{};
    gtk_combo_box_set_active(GTK_COMBO_BOX(c->hardware), a.dual ? 1 : 0);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(c->sound), a.sound);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(c->pcm), a.pcm);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(c->music), a.music);
    gtk_range_set_value(GTK_RANGE(c->volume), a.volume*100);
    gtk_range_set_value(GTK_RANGE(c->pcmVolume), a.pcmVolume*100);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(c->voice), a.voice);
    c->audio = values;
}

void updateDetails(GtkCtx* c) {
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(c->levelHack), FALSE);
    gtk_widget_set_sensitive(c->levelHack, FALSE);
    int i = selectedIndex(c);
    if (i < 0 || i >= (int)c->entries->size()) {
        gtk_label_set_text(GTK_LABEL(c->detail1), c->entries->empty()
            ? uiLang::tr("No Zero Tolerance ROMs found — use Browse… or drag & drop a .gen/.bin/.md file") : "");
        gtk_label_set_text(GTK_LABEL(c->detail2), "");
        showAudio(c, nullptr);
        gtk_widget_set_sensitive(c->play, FALSE);
        return;
    }
    const launcher::Entry& e = (*c->entries)[(size_t)i];
    std::string d1 = uiLang::tr("Title: ") + e.title + uiLang::tr("    Serial: ") + e.serial;
    std::string d2 = uiLang::tr("Path: ") + e.path;
    gtk_label_set_text(GTK_LABEL(c->detail1), d1.c_str());
    gtk_label_set_text(GTK_LABEL(c->detail2), d2.c_str());
    showAudio(c, e.supported() ? &c->profiles->get(e) : nullptr);
    gtk_widget_set_sensitive(c->levelHack, e.needsConsent());
    gtk_widget_set_sensitive(c->play, e.canPlay(false));
}

void doPlay(GtkCtx* c) {
    int i = selectedIndex(c);
    if (i < 0 || i >= (int)c->entries->size()) return;
    const launcher::Entry& e = (*c->entries)[(size_t)i];
    if (!e.canPlay(gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(c->levelHack)))) return;
    if (e.needsConsent()) {
        auto* dialog = gtk_message_dialog_new(GTK_WINDOW(c->window), GTK_DIALOG_MODAL,
            GTK_MESSAGE_WARNING, GTK_BUTTONS_NONE, "%s", uiLang::tr("Launch this level hack?"));
        gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(dialog), "%s", launcher::riskWarning());
        gtk_dialog_add_buttons(GTK_DIALOG(dialog), uiLang::tr("Cancel"), GTK_RESPONSE_CANCEL, uiLang::tr("Play"), GTK_RESPONSE_ACCEPT, nullptr);
        gtk_dialog_set_default_response(GTK_DIALOG(dialog), GTK_RESPONSE_CANCEL);
        const auto result = gtk_dialog_run(GTK_DIALOG(dialog));
        gtk_widget_destroy(dialog);
        if (result != GTK_RESPONSE_ACCEPT) return;
    }
    c->selectedPath = e.path;
    c->result = LR_PLAY;
    gtk_main_quit();
}

void addRom(GtkCtx* c, const char* path) {
    launcher::Entry e;
    if (!path || !launcher::probeRom(path, e, /*keepUnknown=*/true)) {
        GtkWidget* d = gtk_message_dialog_new(GTK_WINDOW(c->window), GTK_DIALOG_MODAL,
            GTK_MESSAGE_WARNING, GTK_BUTTONS_OK, "%s", uiLang::tr("Not a Mega Drive ROM"));
        gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(d), "%s",
            uiLang::tr("The file does not look like a Sega Mega Drive / Genesis ROM."));
        gtk_dialog_run(GTK_DIALOG(d));
        gtk_widget_destroy(d);
        return;
    }
    for (int i = 0; i < (int)c->entries->size(); ++i)
        if ((*c->entries)[(size_t)i].path == e.path) { selectRow(c, i); return; }
    c->entries->insert(c->entries->begin(), e);
    populate(c);
    selectRow(c, 0);
}

// ─── Сигналы ─────────────────────────────────────────────────────────────────────
void onPlay(GtkButton*, gpointer u)  { doPlay((GtkCtx*)u); }
void onQuit(GtkButton*, gpointer u)  { GtkCtx* c = (GtkCtx*)u; c->result = LR_QUIT; gtk_main_quit(); }
void onRowActivated(GtkTreeView*, GtkTreePath*, GtkTreeViewColumn*, gpointer u) { doPlay((GtkCtx*)u); }
void onSelChanged(GtkTreeSelection*, gpointer u) { updateDetails((GtkCtx*)u); }
gboolean onDelete(GtkWidget*, GdkEvent*, gpointer u) { GtkCtx* c = (GtkCtx*)u; c->result = LR_QUIT; gtk_main_quit(); return TRUE; }

void onBrowse(GtkButton*, gpointer u) {
    GtkCtx* c = (GtkCtx*)u;
    GtkWidget* dlg = gtk_file_chooser_dialog_new(uiLang::tr("Choose a Mega Drive ROM"), GTK_WINDOW(c->window),
        GTK_FILE_CHOOSER_ACTION_OPEN, uiLang::tr("_Cancel"), GTK_RESPONSE_CANCEL, uiLang::tr("_Open"), GTK_RESPONSE_ACCEPT, nullptr);
    GtkFileFilter* f = gtk_file_filter_new();
    gtk_file_filter_set_name(f, "Mega Drive ROM (*.gen, *.bin, *.md)");
    gtk_file_filter_add_pattern(f, "*.gen");
    gtk_file_filter_add_pattern(f, "*.bin");
    gtk_file_filter_add_pattern(f, "*.md");
    gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(dlg), f);
    if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT) {
        char* fn = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dlg));
        if (fn) { addRom(c, fn); g_free(fn); }
    }
    gtk_widget_destroy(dlg);
}

void onDrop(GtkWidget*, GdkDragContext* dctx, gint, gint, GtkSelectionData* data,
            guint, guint time, gpointer u) {
    GtkCtx* c = (GtkCtx*)u;
    gchar** uris = gtk_selection_data_get_uris(data);
    if (uris && uris[0]) {
        char* path = g_filename_from_uri(uris[0], nullptr, nullptr);
        if (path) { addRom(c, path); g_free(path); }
    }
    if (uris) g_strfreev(uris);
    gtk_drag_finish(dctx, TRUE, FALSE, time);
}

void addTextColumn(GtkCtx* c, const char* title, int col, gfloat xalign) {
    GtkCellRenderer* r = gtk_cell_renderer_text_new();
    g_object_set(r, "xalign", xalign, nullptr);
    GtkTreeViewColumn* tc = gtk_tree_view_column_new_with_attributes(title, r,
        "text", col, "foreground", COL_FG, "foreground-set", COL_FGSET, nullptr);
    gtk_tree_view_column_set_resizable(tc, TRUE);
    gtk_tree_view_append_column(GTK_TREE_VIEW(c->tree), tc);
}

} // anonymous namespace

namespace launcher {

LaunchChoice runNative(const std::string& preselect, AudioProfiles& audio) {
    State st = makeState(preselect);   // общий скан + предвыбор (печатает список найденных ROM)

    if (!gtk_init_check(nullptr, nullptr)) {
        std::fprintf(stderr, "launcher: GTK init failed, using autodetected ROM\n");
        return {preselect, {}};              // без дисплея — как SDL-фолбэк при сбое init
    }

    for (;;) {
    GtkCtx c;
    c.entries = &st.entries;
    c.profiles = &audio;

    c.window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    { char gt[64]; std::snprintf(gt, sizeof gt, uiLang::tr("ZTPP v%s — Select a ROM"), ztppVersion());
      gtk_window_set_title(GTK_WINDOW(c.window), gt); }
    gtk_window_set_default_size(GTK_WINDOW(c.window), 640, 520);
    gtk_window_set_position(GTK_WINDOW(c.window), GTK_WIN_POS_CENTER);
    g_signal_connect(c.window, "delete-event", G_CALLBACK(onDelete), &c);

    GtkWidget* vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_container_set_border_width(GTK_CONTAINER(vbox), 10);
    gtk_container_add(GTK_CONTAINER(c.window), vbox);

    GtkWidget* header = gtk_label_new(nullptr);
    gtk_label_set_markup(GTK_LABEL(header), uiLang::russian() ?
        "<b>Zero Tolerance — Порт на C++</b>\n<span size='small'>Выберите ROM, перетащите файл в окно или нажмите «Обзор…»</span>" :
        "<b>Zero Tolerance — C++ Port</b>\n<span size='small'>Select a ROM to launch  ·  drag &amp; drop or Browse to add one</span>");
    gtk_label_set_xalign(GTK_LABEL(header), 0.0f);
    gtk_box_pack_start(GTK_BOX(vbox), header, FALSE, FALSE, 0);

    // Список
    c.store = gtk_list_store_new(N_COLS, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING,
                                 G_TYPE_STRING, G_TYPE_STRING, G_TYPE_BOOLEAN);
    c.tree = gtk_tree_view_new_with_model(GTK_TREE_MODEL(c.store));
    gtk_tree_view_set_grid_lines(GTK_TREE_VIEW(c.tree), GTK_TREE_VIEW_GRID_LINES_HORIZONTAL);
    addTextColumn(&c, uiLang::tr("File"),   COL_FILE,   0.0f);
    addTextColumn(&c, uiLang::tr("Build"),  COL_BUILD,  0.0f);
    addTextColumn(&c, uiLang::tr("Size"),   COL_SIZE,   1.0f);
    addTextColumn(&c, uiLang::tr("Status"), COL_STATUS, 0.0f);
    g_signal_connect(c.tree, "row-activated", G_CALLBACK(onRowActivated), &c);
    g_signal_connect(gtk_tree_view_get_selection(GTK_TREE_VIEW(c.tree)), "changed", G_CALLBACK(onSelChanged), &c);

    GtkWidget* scroll = gtk_scrolled_window_new(nullptr, nullptr);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(scroll), GTK_SHADOW_IN);
    gtk_container_add(GTK_CONTAINER(scroll), c.tree);
    gtk_box_pack_start(GTK_BOX(vbox), scroll, TRUE, TRUE, 0);

    // Детали
    c.detail1 = gtk_label_new("");
    c.detail2 = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(c.detail1), 0.0f);
    gtk_label_set_xalign(GTK_LABEL(c.detail2), 0.0f);
    gtk_label_set_ellipsize(GTK_LABEL(c.detail2), PANGO_ELLIPSIZE_MIDDLE);
    gtk_box_pack_start(GTK_BOX(vbox), c.detail1, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(vbox), c.detail2, FALSE, FALSE, 0);

    c.controls = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_box_pack_start(GTK_BOX(vbox), c.controls, FALSE, FALSE, 0);
    auto* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    auto* sliders = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_pack_start(GTK_BOX(c.controls), row, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(c.controls), sliders, FALSE, FALSE, 0);
    c.hardware = gtk_combo_box_text_new();
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(c.hardware), uiLang::tr("Original YM2612"));
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(c.hardware), uiLang::tr("Dual YM2612"));
    c.voice = gtk_check_button_new_with_label(uiLang::tr("Voice"));
    c.sound = gtk_check_button_new_with_label(uiLang::tr("Sound"));
    c.music = gtk_check_button_new_with_label(uiLang::tr("Music"));
    c.pcm = gtk_check_button_new_with_label(uiLang::tr("PCM MUSIC"));
    for (auto* widget : {gtk_label_new(uiLang::tr("Audio")), c.hardware, c.sound, c.music, c.pcm, c.voice})
        gtk_box_pack_start(GTK_BOX(row), widget, FALSE, FALSE, 0);
    c.volume = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 0, 100, 1);
    c.pcmVolume = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 0, 100, 1);
    gtk_box_set_homogeneous(GTK_BOX(sliders), TRUE);
    auto addSlider = [&](const char* title, GtkWidget* slider) {
        auto* column = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
        gtk_box_pack_start(GTK_BOX(column), gtk_label_new(title), FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(column), slider, TRUE, TRUE, 0);
        gtk_box_pack_start(GTK_BOX(sliders), column, TRUE, TRUE, 0);
        gtk_scale_set_value_pos(GTK_SCALE(slider), GTK_POS_RIGHT);
        g_signal_connect(slider, "value-changed", G_CALLBACK(audioChanged), &c);
        return column;
    };
    addSlider(uiLang::tr("Volume (%)"), c.volume);
    auto* pcmColumn = addSlider(uiLang::tr("PCM music volume (%)"), c.pcmVolume);
    g_object_bind_property(c.pcm, "active", pcmColumn, "sensitive", G_BINDING_SYNC_CREATE);
    g_signal_connect(c.hardware, "changed", G_CALLBACK(audioChanged), &c);
    for (auto* toggle : {c.sound, c.music, c.pcm, c.voice})
        g_signal_connect(toggle, "toggled", G_CALLBACK(audioChanged), &c);

    // Кнопки: Browse слева, Quit+Play справа
    GtkWidget* hbox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget* browse = gtk_button_new_with_label(uiLang::tr("Browse…"));
    GtkWidget* quit   = gtk_button_new_with_label(uiLang::tr("Quit"));
    c.play            = gtk_button_new_with_label(uiLang::tr("Play"));
    g_signal_connect(browse,  "clicked", G_CALLBACK(onBrowse), &c);
    g_signal_connect(quit,    "clicked", G_CALLBACK(onQuit),   &c);
    g_signal_connect(c.play,  "clicked", G_CALLBACK(onPlay),   &c);
    gtk_box_pack_start(GTK_BOX(hbox), browse, FALSE, FALSE, 0);
    c.levelHack = gtk_check_button_new_with_label(uiLang::tr("Level Hack"));
    gtk_box_pack_start(GTK_BOX(hbox), c.levelHack, FALSE, FALSE, 0);
    g_signal_connect(c.levelHack, "toggled", G_CALLBACK(+[](GtkToggleButton* button, gpointer data) {
        gtk_widget_set_sensitive(GTK_WIDGET(data), gtk_toggle_button_get_active(button));
    }), c.play);
    auto* language = gtk_combo_box_text_new();
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(language), "English");
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(language), "Русский");
    gtk_combo_box_set_active(GTK_COMBO_BOX(language), uiLang::russian() ? 1 : 0);
    gtk_widget_set_tooltip_text(language, "Language / Язык");
    gtk_box_pack_start(GTK_BOX(hbox), language, FALSE, FALSE, 0);
    g_signal_connect(language, "changed", G_CALLBACK(+[](GtkComboBox*, gpointer data) {
        static_cast<GtkCtx*>(data)->result = LR_LANGUAGE;
        gtk_main_quit();
    }), &c);
    gtk_box_pack_end(GTK_BOX(hbox), c.play, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(hbox), quit,   FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(vbox), hbox, FALSE, FALSE, 0);

    // Play = кнопка по умолчанию (Enter)
    gtk_widget_set_can_default(c.play, TRUE);
    gtk_widget_grab_default(c.play);

    // Drag&drop файлов на окно
    gtk_drag_dest_set(c.window, GTK_DEST_DEFAULT_ALL, nullptr, 0, GDK_ACTION_COPY);
    gtk_drag_dest_add_uri_targets(c.window);
    g_signal_connect(c.window, "drag-data-received", G_CALLBACK(onDrop), &c);

    populate(&c);
    if (st.sel >= 0 && st.sel < (int)st.entries.size()) selectRow(&c, st.sel);
    updateDetails(&c);

    gtk_widget_show_all(c.window);
    gtk_main();

    std::string out = (c.result == LR_PLAY) ? c.selectedPath : std::string();
    st.sel = selectedIndex(&c);
    gtk_widget_destroy(c.window);
    while (gtk_events_pending()) gtk_main_iteration();   // дать окну закрыться

    if (c.result == LR_LANGUAGE) { uiLang::toggle(); continue; }
    if (!out.empty()) { std::printf("launcher: selected %s\n", out.c_str()); }
    else                std::printf("launcher: no ROM selected, exit\n");
    return selectedRom(st, out);
    }
}

} // namespace launcher

#endif // ZTPP_GTK_LAUNCHER
