#include "table.h"
#include <QApplication>
#include <QMainWindow>
#include <QToolBar>
#include <QStatusBar>
#include <QMenuBar>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QTimer>
#include <QSpinBox>
#include <QStackedWidget>
#include <QListWidget>
#include <QVBoxLayout>
#include <QMessageBox>
#include <QSettings>
#include <QStandardPaths>
#include <glib.h>

static QString asset(const char *folder, const QString &name) {
    g_autofree char *path = asset_path(folder, name.toUtf8().constData());
    return QString::fromUtf8(path);
}

static bool desktopAnimationsEnabled() {
    if (qEnvironmentVariableIsSet("TABLETOP_REDUCE_MOTION"))
        return false;
    const QString file = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/kdeglobals";
    QSettings settings(file, QSettings::IniFormat);
    return settings.value(QStringLiteral("KDE/AnimationDurationFactor"), 1.0).toDouble() > 0;
}

class Board final : public QWidget {
  public:
    Board() {
        setMinimumSize(320, 220);
        setMouseTracking(true);
    }

    void paintEvent(QPaintEvent *) override {
        const auto scale = devicePixelRatioF();
        QImage frame(size() * scale, QImage::Format_ARGB32_Premultiplied);
        frame.setDevicePixelRatio(scale);
        auto surface = cairo_image_surface_create_for_data(frame.bits(), CAIRO_FORMAT_ARGB32, frame.width(),
                                                           frame.height(), frame.bytesPerLine());
        auto cr = cairo_create(surface);
        cairo_scale(cr, scale, scale);
        table_draw(cr, width(), height());
        cairo_destroy(cr);
        cairo_surface_destroy(surface);
        QPainter(this).drawImage(0, 0, frame);
    }

    void mousePressEvent(QMouseEvent *e) override {
        table_click(e->position().x(), e->position().y(), width(), height(), e->button() == Qt::RightButton);
        update();
    }

    void mouseMoveEvent(QMouseEvent *e) override {
        if (table_motion(e->position().x(), e->position().y(), width(), height()))
            update();
    }
};

class Window final : public QMainWindow {
    QStackedWidget *pages = new QStackedWidget;
    QListWidget *library = new QListWidget;
    Board *board = new Board;
    QToolBar *tools = addToolBar(tr("Game"));
    QAction *back;
    QMenu *variants;
    QToolBar *actions = new QToolBar(tr("Moves"), this);
    QTimer clock, smoke;
    int visited = 0, settingsFrame = 0;

    void home() {
        table_leave();
        pages->setCurrentWidget(library);
        setWindowTitle(tr("Tabletop"));
        back->setEnabled(false);
        variants->menuAction()->setVisible(false);
        actions->hide();
        statusBar()->showMessage(tr("Select a game to continue or start a new table"));
        library->setFocus();
    }

    void openGame(int index) {
        if (table.busy || index < 0)
            return;
        table_open(index);
        actions->hide();
        pages->setCurrentWidget(board);
        back->setEnabled(true);
        variants->clear();
        for (int i = 0; table.game->variants[i]; i++)
            variants->addAction(QString::fromUtf8(table.game->variants[i]), this, [i] { table_new(i); });
        variants->menuAction()->setVisible(true);
        setWindowTitle(QString::fromUtf8(table.game->title) + tr(" — Tabletop"));
        statusBar()->showMessage(tr("Opening game…"));
        board->update();
    }

    void refresh() {
        statusBar()->showMessage(QString::fromUtf8(table.status));
        for (auto action : actions->actions()) {
            actions->removeAction(action);
            action->deleteLater();
        }
        if (table.maximum > table.minimum) {
            auto value = new QSpinBox;
            value->setRange(table.minimum, table.maximum);
            value->setValue(table.value);
            if (table.game == &games[0]) {
                value->setPrefix(tr("Power "));
                value->setSuffix("%");
            }
            connect(value, &QSpinBox::valueChanged, this, [](int n) { table.value = n; });
            actions->addWidget(value);
        }
        for (int i = 0; i < table.count; i++) {
            auto button = new QPushButton(QString::fromUtf8(table.actions[i].label));
            connect(button, &QPushButton::clicked, this, [i] { table_act(i); });
            actions->addWidget(button);
        }
        actions->setVisible(table.count > 0);
    }

  public:
    Window() {
        resize(1120, 760);
        setCentralWidget(pages);
        pages->addWidget(library);
        pages->addWidget(board);
        library->setViewMode(QListView::IconMode);
        library->setMovement(QListView::Static);
        library->setResizeMode(QListView::Adjust);
        library->setIconSize(QSize(308, 193));
        library->setGridSize(QSize(344, 245));
        library->setWordWrap(true);
        library->setFrameShape(QFrame::NoFrame);
        library->setEditTriggers(QAbstractItemView::NoEditTriggers);
        for (const auto &game : games) {
            QIcon cover(asset("covers", QString::fromUtf8(game.name) + ".png"));
            if (qEnvironmentVariableIsSet("TABLETOP_SMOKE") && cover.pixmap(96).isNull())
                qFatal("Missing cover");
            auto item = new QListWidgetItem(
                cover, QString::fromUtf8(game.title) + "\n" + QString::fromUtf8(game.description), library);
            item->setTextAlignment(Qt::AlignCenter);
        }
        connect(library, &QListWidget::itemActivated, this,
                [this](QListWidgetItem *item) { openGame(library->row(item)); });
        auto gameMenu = menuBar()->addMenu(tr("&Game"));
        back = gameMenu->addAction(QIcon::fromTheme("go-previous"), tr("Game &library"), this,
                                   [this] { home(); });
        back->setShortcut(QKeySequence::Back);
        variants = gameMenu->addMenu(QIcon::fromTheme("document-new"), tr("&New game"));
        gameMenu->addAction(QIcon::fromTheme("edit-undo"), tr("&Undo"), this, [] { table_command("undo"); })
            ->setShortcut(QKeySequence::Undo);
        gameMenu->addAction(QIcon::fromTheme("edit-redo"), tr("&Redo"), this, [] { table_command("redo"); })
            ->setShortcut(QKeySequence::Redo);
        gameMenu->addAction(QIcon::fromTheme("help-hint"), tr("&Hint"), this, [] { table_command("hint"); })
            ->setShortcut(QKeySequence(tr("Ctrl+H")));
        gameMenu->addAction(tr("&Auto finish"), this, [] { table_command("autoFinish"); })
            ->setShortcut(QKeySequence(tr("Ctrl+E")));
        gameMenu->addSeparator();
        gameMenu->addAction(QIcon::fromTheme("application-exit"), tr("&Quit"), this, &Window::close)
            ->setShortcut(QKeySequence::Quit);
        tools->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        tools->addAction(back);
        tools->addAction(variants->menuAction());
        for (int i = 0; i < GAME_COUNT; i++) {
            auto action =
                menuBar()->addAction(QString::fromUtf8(games[i].title), this, [this, i] { openGame(i); });
            action->setShortcut(QKeySequence(QString("Ctrl+%1").arg(i + 1)));
        }
        actions->setMovable(false);
        addToolBar(Qt::BottomToolBarArea, actions);
        home();
        connect(&clock, &QTimer::timeout, this, [this] {
            if (settingsFrame++ % 60 == 0)
                table_set_animations_enabled(desktopAnimationsEnabled());
            int event = table_tick();
            library->setEnabled(!table.busy);
            actions->setEnabled(!table.busy);
            variants->setEnabled(!table.busy && !table.replay);
            if (event == REFRESH && table.game)
                refresh();
            if (event != IDLE)
                board->update();
        });
        clock.setTimerType(Qt::PreciseTimer);
        clock.start(16);
        if (qEnvironmentVariableIsSet("TABLETOP_SMOKE")) {
            connect(&smoke, &QTimer::timeout, this, [this] {
                if (table.busy || table_animating())
                    return;
                if (table.error)
                    qFatal("Game failed to load");
                if (visited == GAME_COUNT) {
                    close();
                    return;
                }
                home();
                openGame(visited++);
            });
            smoke.start(250);
        }
    }
};

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    app.setApplicationName("Tabletop");
    app.setDesktopFileName("com.tabletop.games");
    app.setWindowIcon(QIcon(asset(".", "tabletop.png")));
    if (!table_init()) {
        if (!qEnvironmentVariableIsSet("TABLETOP_SMOKE"))
            QMessageBox::critical(
                nullptr, "Tabletop",
                "Could not start the engine. Check the engine folder or set TABLETOP_ENGINE.");
        return 1;
    }
    Window window;
    window.show();
    int status = app.exec();
    table_stop();
    return status;
}
