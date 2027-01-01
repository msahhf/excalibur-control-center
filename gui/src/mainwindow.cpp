#include "mainwindow.h"

#include "app/identity.h"
#include "app/diagnostics.h"
#include "app/telemetrymodel.h"
#include "app/usersettings.h"
#include "app/updatechecker.h"
#include "app/version.h"
#include "util/versioncompare.h"
#include "navigation/pagecontainer.h"
#include "navigation/sidebar.h"
#include "pages/aboutpage.h"
#include "pages/coolingpage.h"
#include "pages/dashboardpage.h"
#include "pages/devicepage.h"
#include "pages/diagnosticspage.h"
#include "pages/lightingpage.h"
#include "pages/pcmodepage.h"
#include "pages/settingspage.h"
#include "theme/theme.h"

#include <QAction>
#include <QApplication>
#include <QCloseEvent>
#include <QGraphicsOpacityEffect>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QIcon>
#include <QKeyEvent>
#include <QMenu>
#include <QPalette>
#include <QPropertyAnimation>
#include <QShowEvent>
#include <QStyleHints>
#include <QSystemTrayIcon>
#include <QDateTime>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    setWindowTitle(AppIdentity::displayName());
    setWindowIcon(QApplication::windowIcon());
    setMinimumSize(1000, 650);
    resize(1100, 700);

    // The window owns initial focus so child widgets do not show a keyboard
    // focus ring until the user actually navigates with the keyboard.
    setFocusPolicy(Qt::StrongFocus);

    m_model = new TelemetryModel(this);
    m_sysInfo = readSystemInfo();

    // The diagnostics viewer is rebuilt from the same snapshot (single source).
    // Connected ONCE here, not in installCentral(): the receiver is `this`
    // (MainWindow), which survives a theme rebuild, so re-connecting there would
    // accumulate duplicate slots on every theme change.
    connect(m_model, &TelemetryModel::updated, this, [this]() { refreshDiagnostics(); });

    // Apply the resolved theme before any widget is built, then build the shell.
    applyThemeTokens();
    installCentral();
    setupTray();
    refreshDiagnostics();

    UserSettings &us = UserSettings::instance();
    connect(&us, &UserSettings::themeChanged, this, &MainWindow::onThemeChanged);
    connect(&us, &UserSettings::tempUnitChanged, this, &MainWindow::onTempUnitChanged);
    connect(&us, &UserSettings::refreshMsChanged, this, &MainWindow::onRefreshChanged);

    // Follow the OS colour scheme while the preference is "System".
    // QStyleHints::colorScheme() (Qt >= 6.5) is not available on older Qt; there
    // the System theme is resolved once from the palette instead (see below).
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    connect(qApp->styleHints(), &QStyleHints::colorSchemeChanged, this, [this]() {
        if (UserSettings::instance().theme() == UserSettings::AppTheme::System)
            onThemeChanged();
    });
#endif

    m_model->start(us.refreshMs());

    // Update check: read-only metadata request, user can disable it; disabled
    // entirely in tests/CI through EXCALIBUR_NO_UPDATE_CHECK.
    m_updates = new UpdateChecker(this);
    connect(m_updates, &UpdateChecker::updateAvailable, this,
            [this](const QString &latest, const QString &, const QString &url) {
                m_latestVersion = latest;
                m_latestUrl = url;
                refreshUpdateUi();
            });
    connect(m_updates, &UpdateChecker::upToDate, this, [this](const QString &) {
        m_latestVersion.clear();
        m_latestUrl.clear();
        refreshUpdateUi();
        if (m_settingsPage)
            m_settingsPage->setUpdateStatus(tr("You are running the latest version (v%1).")
                                                .arg(QString::fromLatin1(AppVersion::string())));
    });
    connect(m_updates, &UpdateChecker::failed, this, [this](const QString &reason) {
        if (m_settingsPage)
            m_settingsPage->setUpdateStatus(
                tr("Update check failed: %1").arg(reason), true);
    });

    m_latestVersion = us.latestVersion();
    m_latestUrl = QStringLiteral("https://github.com/msahhf/excalibur-control-center/releases/latest");
    if (compareVersionStrings(m_latestVersion, QString::fromLatin1(AppVersion::string())) <= 0)
        m_latestVersion.clear();
    refreshUpdateUi();
    QTimer::singleShot(1500, this, [this]() {
        if (m_updates)
            m_updates->check(false);
    });
}

void MainWindow::applyUpdateState()
{
    if (m_dashboard) {
        const bool newer = !m_latestVersion.isEmpty()
                           && compareVersionStrings(m_latestVersion,
                                                    QString::fromLatin1(AppVersion::string())) > 0;
        m_dashboard->setAvailableUpdate(newer ? m_latestVersion : QString(), m_latestUrl);
    }
    if (m_settingsPage && !m_latestVersion.isEmpty()
        && compareVersionStrings(m_latestVersion, QString::fromLatin1(AppVersion::string())) > 0) {
        m_settingsPage->setUpdateStatus(
            tr("Your version is not up to date: v%1 is available (you have v%2).")
                .arg(m_latestVersion, QString::fromLatin1(AppVersion::string())));
    }
}

void MainWindow::refreshUpdateUi()
{
    applyUpdateState();
}

void MainWindow::applyThemeTokens()
{
    const UserSettings::AppTheme pref = UserSettings::instance().theme();
    Theme::Mode mode;
    if (pref == UserSettings::AppTheme::Light) {
        mode = Theme::Mode::Light;
    } else if (pref == UserSettings::AppTheme::Dark) {
        mode = Theme::Mode::Dark;
    } else {
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
        const Qt::ColorScheme scheme = qApp->styleHints()->colorScheme();
        mode = (scheme == Qt::ColorScheme::Light) ? Theme::Mode::Light : Theme::Mode::Dark;
#else
        // Qt < 6.5 has no QStyleHints::colorScheme(); infer System from the palette.
        const QColor window = qApp->palette().color(QPalette::Window);
        mode = (window.lightness() >= 128) ? Theme::Mode::Light : Theme::Mode::Dark;
#endif
    }
    Theme::setMode(mode);
    Theme::applyApplicationPalette();
}

void MainWindow::installCentral()
{
    auto *central = new QWidget(this);
    QPalette p = central->palette();
    p.setColor(QPalette::Window, Theme::background());
    central->setPalette(p);
    central->setAutoFillBackground(true);

    auto *root = new QHBoxLayout(central);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    m_sidebar = new Sidebar(central);
    m_pages = new PageContainer(central);

    m_dashboard = new DashboardPage;
    m_cooling = new CoolingPage;
    m_pcMode = new PcModePage;
    m_lighting = new LightingPage;
    m_device = new DevicePage;
    m_diagnostics = new DiagnosticsPage;
    m_settingsPage = new SettingsPage;
    m_about = new AboutPage;

    m_pages->addPage(m_dashboard);    // 0
    m_pages->addPage(m_cooling);      // 1
    m_pages->addPage(m_pcMode);       // 2
    m_pages->addPage(m_lighting);     // 3
    m_pages->addPage(m_device);       // 4
    m_pages->addPage(m_diagnostics);  // 5
    m_pages->addPage(m_settingsPage); // 6
    m_pages->addPage(m_about);        // 7

    root->addWidget(m_sidebar);
    root->addWidget(m_pages, 1);

    setCentralWidget(central); // takes ownership; deletes any previous central

    m_sidebar->addSection(tr("MONITOR"));
    m_sidebar->addItem(tr("Dashboard"), Sidebar::Icon::Dashboard);
    m_sidebar->addItem(tr("Cooling"), Sidebar::Icon::Cooling);
    m_sidebar->addSection(tr("CONTROL"));
    m_sidebar->addItem(tr("PC mode"), Sidebar::Icon::Power);
    m_sidebar->addItem(tr("Lighting"), Sidebar::Icon::Lighting);
    m_sidebar->addSection(tr("SYSTEM"));
    m_sidebar->addItem(tr("Device"), Sidebar::Icon::Device);
    m_sidebar->addItem(tr("Diagnostics"), Sidebar::Icon::Diagnostics);
    m_sidebar->addItem(tr("Settings"), Sidebar::Icon::Settings);
    m_sidebar->addBottomItem(tr("About"), Sidebar::Icon::About);

    connect(m_sidebar, &Sidebar::pageSelected, this, &MainWindow::gotoPage);
    connect(m_settingsPage, &SettingsPage::checkUpdatesRequested, this, [this]() {
        if (m_updates)
            m_updates->check(true);
    });
    applyUpdateState();

    // Telemetry: single source of truth; pages receive snapshots, never sysfs.
    connect(m_model, &TelemetryModel::updated, m_dashboard, &DashboardPage::setSnapshot);
    connect(m_model, &TelemetryModel::updated, m_cooling, &CoolingPage::setTelemetry);
    connect(m_model, &TelemetryModel::updated, m_pcMode, &PcModePage::setTelemetry);
    connect(m_model, &TelemetryModel::updated, m_lighting, &LightingPage::setTelemetry);
    connect(m_model, &TelemetryModel::updated, m_device, &DevicePage::setSnapshot);
    connect(m_model, &TelemetryModel::updated, this, [this](const TelemetrySnapshot &s) {
        if (!m_sidebar)
            return;
        const bool ok = s.deviceFound;
        m_sidebar->setDriverStatus(ok, ok ? tr("excalibur-wmi connected")
                                          : tr("Driver not loaded"));
    });

    // The two opt-in hardware actions: the page asks, the model writes through
    // the driver's gate, the page reports the outcome. The window never writes
    // to sysfs itself.
    connect(m_pcMode, &PcModePage::powerModeRequested, this, [this](int mode) {
        m_pcMode->showPowerModeResult(m_model->setPowerMode(mode));
    });
    connect(m_lighting, &LightingPage::rgbRequested, this,
            [this](const Lighting::Command &cmd) {
                m_lighting->showRgbResult(m_model->setRgb(cmd));
            });

    m_pages->setCurrentIndex(0);
    m_sidebar->setCurrentIndex(0);
}

void MainWindow::rebuildCentral()
{
    const int current = m_pages ? m_pages->currentIndex() : 0;
    installCentral();
    m_pages->setCurrentIndex(current);
    m_sidebar->setCurrentIndex(current);
    // All pages were just recreated, so hydrate them from the last snapshot
    // immediately (a steady sensor may not emit again for a while).
    pushAllTelemetry();
}

void MainWindow::gotoPage(int index)
{
    m_pages->setCurrentIndex(index);
    m_sidebar->setCurrentIndex(index);
    pushCurrentTelemetry(index);
    refreshDiagnostics(); // reflect the new current page
}

void MainWindow::pushCurrentTelemetry(int index)
{
    const TelemetrySnapshot &s = m_model->snapshot();
    const QVector<HistorySample> &h = m_model->history();

    switch (index) {
    case 0:
        m_dashboard->setSnapshot(s, h);
        break;
    case 1:
        m_cooling->setTelemetry(s, h);
        break;
    case 2:
        m_pcMode->setTelemetry(s, h);
        break;
    case 3:
        m_lighting->setTelemetry(s, h);
        break;
    case 4:
        m_device->setSnapshot(s, h);
        break;
    default:
        break; // Diagnostics / Settings / About get their own updates
    }
}

void MainWindow::pushAllTelemetry()
{
    const TelemetrySnapshot &s = m_model->snapshot();
    const QVector<HistorySample> &h = m_model->history();
    m_dashboard->setSnapshot(s, h);
    m_cooling->setTelemetry(s, h);
    m_pcMode->setTelemetry(s, h);
    m_lighting->setTelemetry(s, h);
    m_device->setSnapshot(s, h);
    refreshDiagnostics();
}

QString MainWindow::pageName(int index) const
{
    switch (index) {
    case 0: return tr("Dashboard");
    case 1: return tr("Cooling");
    case 2: return tr("PC mode");
    case 3: return tr("Lighting");
    case 4: return tr("Device");
    case 5: return tr("Diagnostics");
    case 6: return tr("Settings");
    case 7: return tr("About");
    default: break;
    }
    return QString();
}

void MainWindow::refreshDiagnostics()
{
    if (!m_diagnostics || !m_model || !m_pages)
        return;

    DiagnosticsContext ctx;
    ctx.currentPage = pageName(m_pages->currentIndex());
    ctx.trayAvailable = m_tray != nullptr;
    ctx.trayVisible = m_tray && m_tray->isVisible();
    ctx.singleInstance = true; // this process holds the lock

    const DiagnosticsSnapshot d =
        buildDiagnostics(m_model->snapshot(), m_model->history(), m_sysInfo, ctx);
    m_diagnostics->setSnapshot(d);
}

void MainWindow::onThemeChanged()
{
    // Defer: a theme change is usually triggered from a Settings combo, and
    // rebuilding the shell (which destroys that combo) must not run inside its
    // own signal. One event-loop turn later is still instant to the user.
    QTimer::singleShot(0, this, [this]() {
        applyThemeTokens();
        rebuildCentral();
    });
}

void MainWindow::onTempUnitChanged()
{
    // Re-render the existing snapshot in the new unit; no firmware read.
    pushAllTelemetry();
}

void MainWindow::onRefreshChanged()
{
    m_model->setInterval(UserSettings::instance().refreshMs());
    refreshDiagnostics();
}

void MainWindow::showPage(int index)
{
    gotoPage(index);
}

void MainWindow::keyPressEvent(QKeyEvent *event)
{
    const int count = m_pages->count();
    if (event->modifiers().testFlag(Qt::ControlModifier) && event->key() == Qt::Key_PageDown) {
        gotoPage((m_pages->currentIndex() + 1) % count);
        event->accept();
        return;
    }
    if (event->modifiers().testFlag(Qt::ControlModifier) && event->key() == Qt::Key_PageUp) {
        gotoPage((m_pages->currentIndex() + count - 1) % count);
        event->accept();
        return;
    }
    if (event->modifiers().testFlag(Qt::AltModifier) && event->key() >= Qt::Key_1
        && event->key() <= Qt::Key_1 + count - 1) {
        const int index = event->key() - Qt::Key_1;
        if (index < count)
            gotoPage(index);
        event->accept();
        return;
    }
    QMainWindow::keyPressEvent(event);
}

void MainWindow::showEvent(QShowEvent *event)
{
    QMainWindow::showEvent(event);
    // Deliberately do NOT force keyboard focus here: the window should not steal
    // focus from the desktop/session on startup. Keyboard focus rings only appear
    // once the user navigates with the keyboard (see NavButton::focusInEvent).
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    // The title bar X hides to the tray; exiting is the tray menu's job.
    // The Quit action calls qApp->quit(), which leaves the event loop directly
    // and never reaches this handler, so the two paths cannot cancel each other.
    if (!m_tray) {
        // No system tray: hiding would strand the window (the single-instance
        // lock would then reject a restart), so close for real instead.
        QMainWindow::closeEvent(event);
        return;
    }
    event->ignore();
    hideWindow(); // stores the window state, hides, refreshes diagnostics
}

void MainWindow::playIntro()
{
    if (!qEnvironmentVariableIsEmpty("EXCALIBUR_NO_ANIM"))
        return;

    // Window fades in (~250 ms). Usability is never blocked: the window is
    // interactive immediately; opacity is purely visual.
    auto *effect = new QGraphicsOpacityEffect(centralWidget());
    effect->setOpacity(0.0);
    centralWidget()->setGraphicsEffect(effect);
    auto *fade = new QPropertyAnimation(effect, "opacity", this);
    fade->setDuration(250);
    fade->setStartValue(0.0);
    fade->setEndValue(1.0);
    fade->setEasingCurve(QEasingCurve::OutCubic);
    connect(fade, &QPropertyAnimation::finished, this, [this]() {
        centralWidget()->setGraphicsEffect(nullptr);
    });
    fade->start(QAbstractAnimation::DeleteWhenStopped);

    // Dashboard hero and hardware panel settle in with a short stagger.
    m_dashboard->playIntro();
}

void MainWindow::showWindow()
{
    // Restore the pre-hide window state (maximized/fullscreen/normal) instead of
    // forcing normal, and never recreate or animate anything.
    if (m_stateBeforeHide.testFlag(Qt::WindowFullScreen))
        showFullScreen();
    else if (m_stateBeforeHide.testFlag(Qt::WindowMaximized))
        showMaximized();
    else
        showNormal();
    raise();
    activateWindow();
    refreshDiagnostics(); // window/tray visibility changed
}

void MainWindow::hideWindow()
{
    m_stateBeforeHide = windowState();
    hide(); // instant: no fade, no effect, no offset
    refreshDiagnostics();

    // One-time balloon on the very first hide (title bar X or tray toggle) so
    // the user knows the app is still running instead of having exited.
    if (m_tray && !m_trayHintShown) {
        m_trayHintShown = true;
        m_tray->showMessage(AppIdentity::displayName(),
                            tr("Running in the system tray. Use the tray "
                               "icon to reopen or quit."),
                            QSystemTrayIcon::Information, 5000);
    }
}

void MainWindow::toggleVisibility()
{
    if (isVisible())
        hideWindow();
    else
        showWindow();
}

void MainWindow::setupTray()
{
    if (!QSystemTrayIcon::isSystemTrayAvailable())
        return;

    // Native Qt tray with the real EXCALIBUR brand icon (embedded multi-res PNGs,
    // visible on both dark and light panel backgrounds). One icon, created once.
    m_tray = new QSystemTrayIcon(QApplication::windowIcon(), this);
    m_tray->setToolTip(AppIdentity::displayName());

    auto *menu = new QMenu(this);
    auto *openAction = menu->addAction(tr("Open EXCALIBUR Control Center"));
    connect(openAction, &QAction::triggered, this, &MainWindow::showWindow);

    auto *toggleAction = menu->addAction(tr("Show/Hide"));
    connect(toggleAction, &QAction::triggered, this, &MainWindow::toggleVisibility);

    menu->addSeparator();
    auto *quitAction = menu->addAction(tr("Quit"));
    connect(quitAction, &QAction::triggered, qApp, &QApplication::quit);

    m_tray->setContextMenu(menu);

    // Single click toggles; double click raises. Instant, no animation.
    connect(m_tray, &QSystemTrayIcon::activated, this,
            [this](QSystemTrayIcon::ActivationReason reason) {
                if (reason == QSystemTrayIcon::Trigger)
                    toggleVisibility();
                else if (reason == QSystemTrayIcon::DoubleClick)
                    showWindow();
            });

    // Remove the tray icon cleanly on shutdown (no zombie tray entry).
    connect(qApp, &QCoreApplication::aboutToQuit, this, [this]() { m_tray->hide(); });

    m_tray->show();
}
