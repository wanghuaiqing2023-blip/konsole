/*
 *  SPDX-FileCopyrightText: 2019 Tomaz Canabrava <tcanabrava@kde.org>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "TerminalHeaderBar.h"

#include "KonsoleSettings.h"
#include "ViewProperties.h"
#include "konsoledebug.h"
#include "session/SessionController.h"
#include "terminalDisplay/TerminalDisplay.h"
#include "widgets/ViewSplitter.h"

#include <KLocalizedString>
#include <QApplication>
#include <QBoxLayout>
#include <QDrag>
#include <QLabel>
#include <QMimeData>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QSplitter>
#include <QStyleOptionTabBarBase>
#include <QStylePainter>
#include <QTabBar>
#include <QToolButton>

#include <cstdio>

namespace Konsole
{
namespace
{
void printGlobalMouseEvent(const char *message, QObject *receiver, QMouseEvent *event)
{
    auto *receiverWidget = qobject_cast<QWidget *>(receiver);
    QWidget *topLevelWindow = receiverWidget != nullptr ? receiverWidget->window() : nullptr;
    const QPoint rootWindowPos = event->globalPosition().toPoint();
    const QPoint receiverLocalPos = event->pos();
    const QPoint topLevelWindowPos = topLevelWindow != nullptr ? topLevelWindow->mapFromGlobal(rootWindowPos) : QPoint();
    const WId nativeWindowId = topLevelWindow != nullptr ? topLevelWindow->winId() : WId();
    const QByteArray receiverClass = receiver != nullptr ? receiver->metaObject()->className() : "";
    const QByteArray receiverObjectName = receiver != nullptr ? receiver->objectName().toLocal8Bit() : "";

    std::fprintf(stderr,
                 "konsole: %s receiverClass=%s receiverObjectName=%s receiverLocalPos=(%d,%d) topLevelWindowPos=(%d,%d) "
                 "rootWindowPos=(%d,%d) buttons=0x%x nativeWindowId=%llu\n",
                 message,
                 receiverClass.constData(),
                 receiverObjectName.constData(),
                 receiverLocalPos.x(),
                 receiverLocalPos.y(),
                 topLevelWindowPos.x(),
                 topLevelWindowPos.y(),
                 rootWindowPos.x(),
                 rootWindowPos.y(),
                 static_cast<unsigned int>(event->buttons().toInt()),
                 static_cast<unsigned long long>(nativeWindowId));
    std::fflush(stderr);

    qCWarning(KonsoleDebug) << message << "receiverClass=" << receiverClass.constData() << "receiverObjectName=" << receiverObjectName.constData()
                            << "receiverLocalPos=" << receiverLocalPos << "topLevelWindowPos=" << topLevelWindowPos << "rootWindowPos=" << rootWindowPos
                            << "buttons=" << event->buttons() << "nativeWindowId=" << static_cast<qulonglong>(nativeWindowId);
}

void printDragCoordinates(const char *message, QWidget *header, QWidget *eventWidget, QMouseEvent *event, const QPoint &startDrag, bool includeDelta)
{
    const QPoint rootWindowPos = event->globalPosition().toPoint();
    QWidget *topLevelWindow = header != nullptr ? header->window() : nullptr;
    const QPoint topLevelWindowPos = topLevelWindow != nullptr ? topLevelWindow->mapFromGlobal(rootWindowPos) : QPoint();
    const WId nativeWindowId = topLevelWindow != nullptr ? topLevelWindow->winId() : WId();
    const QPoint localPos = eventWidget != nullptr && header != nullptr ? eventWidget->mapTo(header, event->pos()) : event->pos();
    const QPoint delta = localPos - startDrag;

    if (includeDelta) {
        std::fprintf(stderr,
                     "konsole: %s localPos=(%d,%d) topLevelWindowPos=(%d,%d) rootWindowPos=(%d,%d) startLocalPos=(%d,%d) "
                     "delta=(%d,%d) manhattanLength=%d nativeWindowId=%llu\n",
                     message,
                     localPos.x(),
                     localPos.y(),
                     topLevelWindowPos.x(),
                     topLevelWindowPos.y(),
                     rootWindowPos.x(),
                     rootWindowPos.y(),
                     startDrag.x(),
                     startDrag.y(),
                     delta.x(),
                     delta.y(),
                     delta.manhattanLength(),
                     static_cast<unsigned long long>(nativeWindowId));
    } else {
        std::fprintf(stderr,
                     "konsole: %s localPos=(%d,%d) topLevelWindowPos=(%d,%d) rootWindowPos=(%d,%d) nativeWindowId=%llu\n",
                     message,
                     localPos.x(),
                     localPos.y(),
                     topLevelWindowPos.x(),
                     topLevelWindowPos.y(),
                     rootWindowPos.x(),
                     rootWindowPos.y(),
                     static_cast<unsigned long long>(nativeWindowId));
    }
    std::fflush(stderr);

    if (includeDelta) {
        qCWarning(KonsoleDebug) << message << "localPos=" << localPos << "topLevelWindowPos=" << topLevelWindowPos << "rootWindowPos=" << rootWindowPos
                                << "startLocalPos=" << startDrag << "delta=" << delta << "manhattanLength=" << delta.manhattanLength()
                                << "nativeWindowId=" << static_cast<qulonglong>(nativeWindowId);
    } else {
        qCWarning(KonsoleDebug) << message << "localPos=" << localPos << "topLevelWindowPos=" << topLevelWindowPos << "rootWindowPos=" << rootWindowPos
                                << "nativeWindowId=" << static_cast<qulonglong>(nativeWindowId);
    }
}
}

TerminalHeaderBar::TerminalHeaderBar(QWidget *parent)
    : QWidget(parent)
{
    static bool appMouseFilterInstalled = false;
    if (!appMouseFilterInstalled) {
        qApp->installEventFilter(this);
        appMouseFilterInstalled = true;
    }

    m_boxLayout = new QBoxLayout(QBoxLayout::LeftToRight);
    m_boxLayout->setSpacing(0);
    m_boxLayout->setContentsMargins(0, 0, 0, 0);

    // Session icon

    m_terminalIcon = new QLabel(this);
    m_terminalIcon->setAlignment(Qt::AlignCenter);
    m_terminalIcon->setFixedSize(20, 20);
    m_terminalIcon->setAttribute(Qt::WA_TransparentForMouseEvents);

    m_boxLayout->addWidget(m_terminalIcon);

    // Status icons

    QLabel **statusIcons[] = {&m_statusIconReadOnly, &m_statusIconCopyInput, &m_statusIconSilence, &m_statusIconActivity, &m_statusIconBell};

    for (auto **statusIcon : statusIcons) {
        *statusIcon = new QLabel(this);
        (*statusIcon)->setAlignment(Qt::AlignCenter);
        (*statusIcon)->setFixedSize(20, 20);
        (*statusIcon)->setVisible(false);
        (*statusIcon)->setAttribute(Qt::WA_TransparentForMouseEvents);

        m_boxLayout->addWidget(*statusIcon);
    }

    m_statusIconReadOnly->setPixmap(QIcon::fromTheme(QStringLiteral("object-locked")).pixmap(QSize(16, 16)));
    m_statusIconCopyInput->setPixmap(QIcon::fromTheme(QStringLiteral("irc-voice")).pixmap(QSize(16, 16)));
    m_statusIconSilence->setPixmap(QIcon::fromTheme(QStringLiteral("system-suspend")).pixmap(QSize(16, 16)));
    m_statusIconActivity->setPixmap(QIcon::fromTheme(QStringLiteral("dialog-information")).pixmap(QSize(16, 16)));
    m_statusIconBell->setPixmap(QIcon::fromTheme(QStringLiteral("notifications")).pixmap(QSize(16, 16)));

    // Title

    m_terminalTitle = new QLabel(this);
    m_terminalTitle->setFont(QApplication::font());
    m_terminalTitle->setAttribute(Qt::WA_TransparentForMouseEvents);

    m_boxLayout->addStretch();
    m_boxLayout->addWidget(m_terminalTitle);
    m_boxLayout->addStretch();

    // Expand button

    m_toggleExpandedMode = new QToolButton(this);
    m_toggleExpandedMode->setIcon(QIcon::fromTheme(QStringLiteral("view-fullscreen"))); // fake 'expand' icon. VDG input?
    m_toggleExpandedMode->setAutoRaise(true);
    m_toggleExpandedMode->setCheckable(true);
    m_toggleExpandedMode->setToolTip(i18nc("@info:tooltip", "Maximize terminal"));

    connect(m_toggleExpandedMode, &QToolButton::clicked, this, &TerminalHeaderBar::requestToggleExpansion);
    m_toggleExpandedMode->installEventFilter(this);

    m_boxLayout->addWidget(m_toggleExpandedMode);

    // Move to new tab button

    m_moveToNewTab = new QToolButton(this);
    m_moveToNewTab->setIcon(QIcon::fromTheme(QStringLiteral("tab-new")));
    m_moveToNewTab->setAutoRaise(true);
    m_moveToNewTab->setToolTip(i18nc("@info:tooltip", "Move terminal to new tab"));

    connect(m_moveToNewTab, &QToolButton::clicked, this, &TerminalHeaderBar::requestMoveToNewTab);
    m_moveToNewTab->installEventFilter(this);

    m_boxLayout->addWidget(m_moveToNewTab);

    // Close button

    m_closeBtn = new QToolButton(this);
    m_closeBtn->setIcon(QIcon::fromTheme(QStringLiteral("tab-close")));
    m_closeBtn->setToolTip(i18nc("@info:tooltip", "Close terminal"));
    m_closeBtn->setObjectName(QStringLiteral("close-terminal-button"));
    m_closeBtn->setAutoRaise(true);
    m_closeBtn->installEventFilter(this);

    m_boxLayout->addWidget(m_closeBtn);

    // The widget itself

    setLayout(m_boxLayout);
    setAutoFillBackground(true);
    setFocusIndicatorState(false);
}

void TerminalHeaderBar::mouseDoubleClickEvent(QMouseEvent *ev)
{
    if (ev->button() != Qt::LeftButton) {
        return;
    }
    m_toggleExpandedMode->click();
}

// Hack until I can detangle the creation of the TerminalViews
void TerminalHeaderBar::finishHeaderSetup(ViewProperties *properties)
{
    auto controller = dynamic_cast<SessionController *>(properties);
    connect(properties, &Konsole::ViewProperties::titleChanged, this, [this, properties] {
        m_terminalTitle->setText(properties->title());
    });
    m_terminalTitle->setText(properties->title());

    connect(properties, &Konsole::ViewProperties::iconChanged, this, [this, properties] {
        m_terminalIcon->setPixmap(properties->icon().pixmap(QSize(22, 22)));
    });
    m_terminalIcon->setPixmap(properties->icon().pixmap(QSize(22, 22)));

    connect(properties, &Konsole::ViewProperties::notificationChanged, this, &Konsole::TerminalHeaderBar::updateNotification);

    connect(properties, &Konsole::ViewProperties::readOnlyChanged, this, &Konsole::TerminalHeaderBar::updateSpecialState);

    connect(properties, &Konsole::ViewProperties::copyInputChanged, this, &Konsole::TerminalHeaderBar::updateSpecialState);

    connect(m_closeBtn, &QToolButton::clicked, controller, &SessionController::closeSession);
}

void TerminalHeaderBar::setFocusIndicatorState(bool focused)
{
    m_terminalIsFocused = focused;
    update();
}

void TerminalHeaderBar::updateNotification(ViewProperties *item, Session::Notification notification, bool enabled)
{
    Q_UNUSED(item)

    switch (notification) {
    case Session::Notification::Silence:
        m_statusIconSilence->setVisible(enabled);
        break;
    case Session::Notification::Activity:
        m_statusIconActivity->setVisible(enabled);
        break;
    case Session::Notification::Bell:
        m_statusIconBell->setVisible(enabled);
        break;
    default:
        break;
    }
}

void TerminalHeaderBar::updateSpecialState(ViewProperties *item)
{
    auto controller = dynamic_cast<SessionController *>(item);

    if (controller != nullptr) {
        m_statusIconReadOnly->setVisible(controller->isReadOnly());
        m_statusIconCopyInput->setVisible(controller->isCopyInputActive());
    }
}

void TerminalHeaderBar::setExpandedMode(bool expand)
{
    if (m_toggleExpandedMode->isChecked() != expand) {
        m_toggleExpandedMode->setChecked(expand);
    }
    if (expand) {
        m_toggleExpandedMode->setToolTip(i18nc("@info:tooltip", "Restore terminal"));
    } else {
        m_toggleExpandedMode->setToolTip(i18nc("@info:tooltip", "Maximize terminal"));
    }
}

void TerminalHeaderBar::paintEvent(QPaintEvent *paintEvent)
{
    /* Try to get the widget that's 10px above this one.
     * If the widget is something else than a TerminalWidget, a TabBar or a QSplitter,
     * draw a 1px line to separate it from the others.
     */

    const auto globalPos = parentWidget()->mapToGlobal(pos());
    auto *widget = qApp->widgetAt(globalPos.x() + 10, globalPos.y() - 10);

    const bool isTabbar = qobject_cast<QTabBar *>(widget) != nullptr;
    const bool isTerminalWidget = qobject_cast<TerminalDisplay *>(widget) != nullptr;
    const bool isSplitter = (qobject_cast<QSplitter *>(widget) != nullptr) || (qobject_cast<QSplitterHandle *>(widget) != nullptr);
    if ((widget != nullptr) && !isTabbar && !isTerminalWidget && !isSplitter) {
        QStyleOptionTabBarBase optTabBase;
        QStylePainter p(this);
        optTabBase.initFrom(this);
        optTabBase.shape = QTabBar::Shape::RoundedSouth;
        optTabBase.documentMode = false;
        p.drawPrimitive(QStyle::PE_FrameTabBarBase, optTabBase);
    }

    QWidget::paintEvent(paintEvent);
    if (!m_terminalIsFocused) {
        auto p = qApp->palette();
        auto shadowColor = p.color(QPalette::ColorRole::Shadow);
        shadowColor.setAlphaF(qreal(0.2) * shadowColor.alphaF()); // same as breeze.

        QPainter painter(this);
        painter.setPen(Qt::NoPen);
        painter.setBrush(shadowColor);
        painter.drawRect(rect());
    }
}

void TerminalHeaderBar::mouseMoveEvent(QMouseEvent *ev)
{
    if (m_toggleExpandedMode->isChecked()) {
        return;
    }
    const auto point = ev->pos() - m_startDrag;
    printDragCoordinates("Terminal header drag move", this, this, ev, m_startDrag, true);
    if (point.manhattanLength() > 10) {
        printDragCoordinates("Starting terminal display drag with X11/root-window coordinates", this, this, ev, m_startDrag, true);
        auto drag = new QDrag(parent());
        auto mimeData = new QMimeData();
        QByteArray payload;
        payload.setNum(qApp->applicationPid());
        mimeData->setData(QStringLiteral("konsole/terminal_display"), payload);
        drag->setMimeData(mimeData);
        drag->exec();
    }
}

void TerminalHeaderBar::mousePressEvent(QMouseEvent *ev)
{
    m_startDrag = ev->pos();
    printDragCoordinates("Terminal header drag press", this, this, ev, m_startDrag, false);
}

void TerminalHeaderBar::mouseReleaseEvent(QMouseEvent *ev)
{
    Q_UNUSED(ev)
}

bool TerminalHeaderBar::eventFilter(QObject *watched, QEvent *event)
{
    if (watched != nullptr && watched->objectName() == QLatin1String("sessionToolbar")) {
        switch (event->type()) {
        case QEvent::MouseButtonPress:
            printGlobalMouseEvent("Konsole sessionToolbar mouse press", watched, static_cast<QMouseEvent *>(event));
            break;
        case QEvent::MouseMove: {
            auto *mouseEvent = static_cast<QMouseEvent *>(event);
            if (mouseEvent->buttons().testFlag(Qt::LeftButton)) {
                printGlobalMouseEvent("Konsole sessionToolbar left-button mouse move", watched, mouseEvent);
            }
            break;
        }
        default:
            break;
        }
    }

    auto *eventWidget = qobject_cast<QWidget *>(watched);
    if (eventWidget == nullptr) {
        return QWidget::eventFilter(watched, event);
    }
    if (eventWidget != m_toggleExpandedMode && eventWidget != m_moveToNewTab && eventWidget != m_closeBtn) {
        return QWidget::eventFilter(watched, event);
    }

    switch (event->type()) {
    case QEvent::MouseButtonPress: {
        auto *mouseEvent = static_cast<QMouseEvent *>(event);
        m_startDrag = eventWidget->mapTo(this, mouseEvent->pos());
        printDragCoordinates("Terminal header child drag press", this, eventWidget, mouseEvent, m_startDrag, false);
        break;
    }
    case QEvent::MouseMove: {
        auto *mouseEvent = static_cast<QMouseEvent *>(event);
        printDragCoordinates("Terminal header child drag move", this, eventWidget, mouseEvent, m_startDrag, true);
        break;
    }
    default:
        break;
    }

    return QWidget::eventFilter(watched, event);
}

QSize TerminalHeaderBar::minimumSizeHint() const
{
    auto height = sizeHint().height();
    return {height, height};
}

QSplitter *TerminalHeaderBar::getTopLevelSplitter()
{
    QWidget *p = parentWidget();
    // This is expected.
    if (qobject_cast<TerminalDisplay *>(p) != nullptr) {
        p = p->parentWidget();
    }

    // this is also expected.
    auto *innerSplitter = qobject_cast<ViewSplitter *>(p);
    if (innerSplitter == nullptr) {
        return nullptr;
    }

    return innerSplitter->getToplevelSplitter();
}

void TerminalHeaderBar::applyVisibilitySettings()
{
    auto *settings = KonsoleSettings::self();
    auto toVisibility = settings->splitViewVisibility();
    const bool singleTerminalView = (getTopLevelSplitter()->findChildren<TerminalDisplay *>().count() == 1);
    switch (toVisibility) {
    case KonsoleSettings::AlwaysShowSplitHeader:
        m_toggleExpandedMode->setDisabled(singleTerminalView);
        setVisible(true);
        break;
    case KonsoleSettings::ShowSplitHeaderWhenNeeded: {
        const bool visible = !(singleTerminalView);
        setVisible(visible);
    } break;
    case KonsoleSettings::AlwaysHideSplitHeader:
        setVisible(false);
    default:
        break;
    }
}

}

#include "moc_TerminalHeaderBar.cpp"
