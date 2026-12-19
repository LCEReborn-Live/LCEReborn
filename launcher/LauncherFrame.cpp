#include "LauncherFrame.hpp"
#include "Widgets.hpp"

#include <QApplication>
#include <QAbstractButton>
#include <QHBoxLayout>
#include <QMainWindow>
#include <QMouseEvent>
#include <QPainter>
#include <QVBoxLayout>
#include <QWindow>

namespace
{
constexpr int kBorder = 6;
constexpr int kTitleHeight = 42;
constexpr int kButton = 28;
enum class Symbol { Minimize, Maximize, Restore, Close };

class CaptionButton final : public QAbstractButton
{
public:
    CaptionButton(Symbol symbol, QWidget* parent) : QAbstractButton(parent)
    {
        setFixedSize(kButton, kButton);
        setFocusPolicy(Qt::TabFocus);
        SetSymbol(symbol);
    }

    void SetSymbol(Symbol symbol)
    {
        mSymbol = symbol;
        const char* label = "";
        switch (symbol)
        {
        case Symbol::Minimize: label = "Minimize"; break;
        case Symbol::Maximize: label = "Maximize"; break;
        case Symbol::Restore: label = "Restore"; break;
        case Symbol::Close: label = "Close"; break;
        }
        setToolTip(QString::fromLatin1(label));
        setAccessibleName(toolTip());
        update();
    }

protected:
    void enterEvent(QEnterEvent* e) override { QAbstractButton::enterEvent(e); update(); }
    void leaveEvent(QEvent* e) override { QAbstractButton::leaveEvent(e); update(); }

    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        const bool hot = underMouse() || hasFocus() || isDown();
        PaintButtonFace(p, rect(), isDown() ? FaceState::Pressed :
                                   hot ? FaceState::Highlighted : FaceState::Normal);
        const int origin = (kButton - 14) / 2 + (isDown() ? 1 : 0);
        p.translate(origin, origin);
        // Draw in integer coordinates. System glyphs vary across font backends.
        for (int shadow = 1; shadow >= 0; --shadow)
        {
            const QColor ink = shadow ? QColor(66, 66, 66) :
                                hot ? GameColours::kHighlight : GameColours::kText;
            auto fill = [&](int x, int y, int w, int h) {
                p.fillRect(x + shadow, y + shadow, w, h, ink);
            };
            switch (mSymbol)
            {
            case Symbol::Minimize:
                fill(1, 10, 12, 2);
                break;
            case Symbol::Maximize:
                fill(1, 1, 12, 2);
                fill(1, 3, 2, 8);
                fill(11, 3, 2, 8);
                fill(1, 11, 12, 2);
                break;
            case Symbol::Restore:
                fill(4, 1, 9, 2);
                fill(11, 3, 2, 7);
                fill(1, 4, 9, 2);
                fill(1, 6, 2, 5);
                fill(8, 6, 2, 5);
                fill(1, 11, 9, 2);
                break;
            case Symbol::Close:
                for (int i = 1; i <= 11; i += 2)
                {
                    fill(i, i, 2, 2);
                    fill(12 - i, i, 2, 2);
                }
                break;
            }
        }
    }

private:
    Symbol mSymbol;
};

class LauncherFrame final : public QWidget
{
public:
    LauncherFrame(QMainWindow& host, QWidget* content)
        : QWidget(&host), mHost(host)
    {
        setMouseTracking(true);
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(kBorder, kBorder, kBorder, kBorder);
        layout->setSpacing(0);
        auto* row = new QHBoxLayout;
        row->setContentsMargins(0, 2, 6, kTitleHeight - kBorder - kButton - 2);
        row->setSpacing(4);
        row->addStretch();
        mMinimize = new CaptionButton(Symbol::Minimize, this);
        mMaximize = new CaptionButton(Symbol::Maximize, this);
        auto* closeButton = new CaptionButton(Symbol::Close, this);
        row->addWidget(mMinimize);
        row->addWidget(mMaximize);
        row->addWidget(closeButton);
        layout->addLayout(row);
        layout->addWidget(content, 1);

        connect(mMinimize, &QAbstractButton::clicked, &host, &QWidget::showMinimized);
        connect(mMaximize, &QAbstractButton::clicked, this, [this] { ToggleMaximized(); });
        connect(closeButton, &QAbstractButton::clicked, &host, &QWidget::close);
        connect(&host, &QWidget::windowTitleChanged, this, [this] { update(); });
        connect(&host, &QWidget::windowIconChanged, this, [this] { update(); });
        host.installEventFilter(this);
        UpdateState();
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (watched == &mHost && event->type() == QEvent::WindowStateChange)
            UpdateState();
        return QWidget::eventFilter(watched, event);
    }

    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.fillRect(rect(), QColor(24, 24, 24));
        p.fillRect(rect().adjusted(2, 2, -2, -2), QColor(119, 119, 119));
        p.fillRect(rect().adjusted(2, 2, -5, -5), QColor(244, 244, 244));
        p.fillRect(rect().adjusted(5, 5, -5, -5), QColor(208, 208, 208));
        p.fillRect(6, kTitleHeight - 2, width() - 12, 2, QColor(76, 76, 76));
        mHost.windowIcon().paint(&p, QRect(10, 9, 26, 26));
        p.setFont(GameFont(16));
        const QRect title(40, 2, qMax(0, mMinimize->x() - 52), 40);
        DrawGameText(p, title, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine,
                     p.fontMetrics().elidedText(mHost.windowTitle(), Qt::ElideRight, title.width()),
                     QColor(52, 52, 52), false);
    }

    void mouseDoubleClickEvent(QMouseEvent* event) override
    {
        const QPoint pos = event->position().toPoint();
        if (event->button() == Qt::LeftButton && pos.y() < kTitleHeight && !Edges(pos))
        {
            mAction = Action::None;
            ToggleMaximized();
            event->accept();
            return;
        }
        QWidget::mouseDoubleClickEvent(event);
    }

    void mousePressEvent(QMouseEvent* event) override
    {
        if (event->button() != Qt::LeftButton)
            return QWidget::mousePressEvent(event);
        const QPoint pos = event->position().toPoint();
        mEdges = Edges(pos);
        mPress = event->globalPosition().toPoint();
        mInitial = mHost.geometry();
        mAction = Action::None;
        if (mEdges)
        {
            QWindow* handle = mHost.windowHandle();
            if (!handle || !handle->startSystemResize(mEdges))
                mAction = Action::Resize;
        }
        else if (pos.y() < kTitleHeight)
            mAction = Action::PendingMove;
        event->accept();
    }

    void mouseMoveEvent(QMouseEvent* event) override
    {
        const QPoint pos = event->position().toPoint();
        if (!(event->buttons() & Qt::LeftButton))
        {
            mAction = Action::None;
            const Qt::Edges edges = Edges(pos);
            if (!edges)
                unsetCursor();
            else if (edges == (Qt::LeftEdge | Qt::TopEdge) || edges == (Qt::RightEdge | Qt::BottomEdge))
                setCursor(Qt::SizeFDiagCursor);
            else if (edges == (Qt::RightEdge | Qt::TopEdge) || edges == (Qt::LeftEdge | Qt::BottomEdge))
                setCursor(Qt::SizeBDiagCursor);
            else
                setCursor(edges & (Qt::LeftEdge | Qt::RightEdge) ? Qt::SizeHorCursor : Qt::SizeVerCursor);
            return;
        }
        const QPoint global = event->globalPosition().toPoint();
        const QPoint delta = global - mPress;
        if (mAction == Action::PendingMove && delta.manhattanLength() >= QApplication::startDragDistance())
        {
            mAction = Action::None;
            QWindow* handle = mHost.windowHandle();
            if (handle && handle->startSystemMove())
                return;
            if (mHost.isMaximized())
            {
                const qreal fraction = qBound(0.0, qreal(pos.x()) / width(), 1.0);
                mHost.showNormal();
                mInitial.moveTopLeft(mPress - QPoint(qRound(fraction * mHost.width()), 22));
            }
            mAction = Action::Move;
        }
        if (mAction == Action::Move)
            mHost.move(mInitial.topLeft() + delta);
        else if (mAction == Action::Resize)
            ResizeManually(delta);
    }

    void mouseReleaseEvent(QMouseEvent* event) override
    {
        if (event->button() == Qt::LeftButton)
            mAction = Action::None;
        QWidget::mouseReleaseEvent(event);
    }

private:
    enum class Action { None, PendingMove, Move, Resize };
    QMainWindow& mHost;
    CaptionButton* mMinimize;
    CaptionButton* mMaximize;
    Action mAction = Action::None;
    Qt::Edges mEdges;
    QPoint mPress;
    QRect mInitial;

    void UpdateState()
    {
        mMaximize->SetSymbol(mHost.isMaximized() ? Symbol::Restore : Symbol::Maximize);
        unsetCursor();
    }

    void ToggleMaximized()
    {
        if (mHost.isMaximized()) mHost.showNormal();
        else mHost.showMaximized();
    }

    Qt::Edges Edges(const QPoint& p) const
    {
        Qt::Edges edges;
        if (mHost.isMaximized() || mHost.isFullScreen())
            return edges;
        if (p.x() < kBorder) edges |= Qt::LeftEdge;
        if (p.x() >= width() - kBorder) edges |= Qt::RightEdge;
        if (p.y() < kBorder) edges |= Qt::TopEdge;
        if (p.y() >= height() - kBorder) edges |= Qt::BottomEdge;
        return edges;
    }

    void ResizeManually(const QPoint& delta)
    {
        // Some platform plugins have no native interactive resize.
        QRect r = mInitial;
        const QSize minimum = mHost.minimumSize().expandedTo(mHost.minimumSizeHint());
        if (mEdges & Qt::LeftEdge) r.setLeft(qMin(r.left() + delta.x(), r.right() - minimum.width() + 1));
        if (mEdges & Qt::RightEdge) r.setRight(qMax(r.right() + delta.x(), r.left() + minimum.width() - 1));
        if (mEdges & Qt::TopEdge) r.setTop(qMin(r.top() + delta.y(), r.bottom() - minimum.height() + 1));
        if (mEdges & Qt::BottomEdge) r.setBottom(qMax(r.bottom() + delta.y(), r.top() + minimum.height() - 1));
        mHost.setGeometry(r);
    }
};
}

void InstallLauncherFrame(QMainWindow& host, QWidget* content)
{
    host.setWindowFlag(Qt::FramelessWindowHint);
    host.setCentralWidget(new LauncherFrame(host, content));
}
