#pragma once
#include "FileShelf.h"
#include "ManageCard.h"
#include "ShelfTheme.h"
#include <QAbstractItemView>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCursor>
#include <QDir>
#include <QEvent>
#include <QFileInfo>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QListWidgetItem>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScreen>
#include <QSet>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QWidget>
#include <cmath>
#include <functional>
#include <utility>
#ifdef Q_OS_WIN
#  include <windows.h>
#  include <dwmapi.h>
#endif
namespace OurLandShelfUi {

struct IShelfPopupOwner {
    virtual ~IShelfPopupOwner() = default;
    virtual QScreen *ownerScreen() const = 0;
    virtual FileShelf *ownerShelf() const = 0;
    virtual bool copyClipboardPreview(quint64 entryId) = 0;
    virtual void onClipboardPreviewClosed(QWidget *popup) = 0;
    virtual void onShelfSearchClosed(QWidget *popup) = 0;
    virtual void onShelfCategoryClosed(QWidget *popup) = 0;
    virtual void onShelfFileBatchClosed(QWidget *popup) = 0;
};
inline QFont yahei(QFont base, qreal pt, QFont::Weight w = QFont::Normal) {
#ifdef Q_OS_WIN
    base.setFamily(QStringLiteral("Microsoft YaHei UI"));
#endif
    base.setPointSizeF(pt);
    base.setWeight(w);
    return base;
}
class ClipboardImagePreview final : public QWidget
{
public:
    ClipboardImagePreview(const QImage &displayImage, int origWidth, int origHeight,
                          quint64 entryId, IShelfPopupOwner *owner)
        : QWidget(nullptr)
        , m_owner(owner)
        , m_image(displayImage)
        , m_origWidth(origWidth)
        , m_origHeight(origHeight)
        , m_entryId(entryId)
    {
        setWindowFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint
                       | Qt::NoDropShadowWindowHint);
        setAttribute(Qt::WA_TranslucentBackground, true);
        setAttribute(Qt::WA_DeleteOnClose, true);
        setAttribute(Qt::WA_NoSystemBackground, true);
        setMouseTracking(true);
        setFocusPolicy(Qt::StrongFocus);
        QScreen *screen = owner && owner->ownerScreen() ? owner->ownerScreen()
                                                   : QGuiApplication::primaryScreen();
        const QRect geo = screen ? screen->geometry() : QRect(0, 0, 960, 720);
        setGeometry(geo);
        layoutCard();
    }

    void copyImage()
    {
        if (m_owner)
            m_owner->copyClipboardPreview(m_entryId);
        m_copied = true;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);
        p.setRenderHint(QPainter::TextAntialiasing, true);
        p.fillRect(rect(), QColor(0, 0, 0, 150));

        QPainterPath card;
        card.addRoundedRect(m_card, 16.0, 16.0);
        p.setPen(QPen(QColor(255, 255, 255, 36), 1.0));
        p.setBrush(QColor(22, 24, 28, 236));
        p.drawPath(card);

        p.setClipPath(QPainterPath());
        QPainterPath imgClip;
        imgClip.addRoundedRect(m_imageBox, 10.0, 10.0);
        p.setClipPath(imgClip);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(8, 8, 10, 255));
        p.drawRect(m_imageBox);
        if (!m_image.isNull()) {
            const QImage scaled = m_image.scaled(m_imageBox.size().toSize(),
                                                 Qt::KeepAspectRatio,
                                                 Qt::SmoothTransformation);
            const QRectF dest(m_imageBox.center().x() - scaled.width() * 0.5,
                              m_imageBox.center().y() - scaled.height() * 0.5,
                              scaled.width(), scaled.height());
            p.drawImage(dest, scaled);
        }
        p.setClipping(false);

        QFont title = font();
#ifdef Q_OS_WIN
        title.setFamily(QStringLiteral("Microsoft YaHei UI"));
#endif
        title.setPointSizeF(10.5);
        title.setWeight(QFont::DemiBold);
        p.setFont(title);
        p.setPen(QColor(240, 242, 246));
        const QString cap = shelfTr("图片预览  %1×%2", "Image Preview  %1x%2")
                                .arg(m_origWidth).arg(m_origHeight);
        p.drawText(m_captionBox, Qt::AlignVCenter | Qt::AlignLeft, cap);

        const bool hot = m_hotCopy;
        QPainterPath btn;
        btn.addRoundedRect(m_copyBtn, 10.0, 10.0);
        p.setPen(Qt::NoPen);
        p.setBrush(hot ? QColor(70, 130, 230) : QColor(55, 110, 210));
        p.drawPath(btn);
        QFont btnFont = title;
        btnFont.setPointSizeF(10.0);
        p.setFont(btnFont);
        p.setPen(QColor(255, 255, 255));
        p.drawText(m_copyBtn, Qt::AlignCenter,
                   m_copied ? shelfTr("已复制", "Copied") : shelfTr("复制", "Copy"));
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        if (event->key() == Qt::Key_Escape) {
            event->accept();
            close();
            return;
        }
        QWidget::keyPressEvent(event);
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        const bool hot = m_copyBtn.contains(event->position());
        if (hot != m_hotCopy) {
            m_hotCopy = hot;
            update(m_copyBtn.toAlignedRect().adjusted(-2, -2, 2, 2));
        }
        setCursor(hot ? Qt::PointingHandCursor : Qt::ArrowCursor);
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton)
            return;
        if (m_copyBtn.contains(event->position())) {
            m_pressedCopy = true;
            return;
        }
        if (!m_card.contains(event->position()))
            close();
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton)
            return;
        if (m_pressedCopy && m_copyBtn.contains(event->position()))
            copyImage();
        m_pressedCopy = false;
    }

    void closeEvent(QCloseEvent *event) override
    {
        if (m_owner) {
            IShelfPopupOwner *owner = m_owner;
            m_owner = nullptr;
            owner->onClipboardPreviewClosed(this);
        }
        QWidget::closeEvent(event);
    }

private:
    void layoutCard()
    {
        const QRectF r = QRectF(rect()).adjusted(24.0, 24.0, -24.0, -24.0);
        const qreal capH = 32.0;
        const qreal btnH = 36.0;
        const qreal gap = 12.0;
        const qreal pad = 18.0;
        QSize maxImg(int(r.width() - pad * 2.0),
                     int(r.height() - pad * 2.0 - capH - btnH - gap * 2.0));
        if (maxImg.width() < 160)
            maxImg.setWidth(160);
        if (maxImg.height() < 120)
            maxImg.setHeight(120);
        QSize vis(1, 1);
        if (!m_image.isNull()) {
            vis = m_image.size();
            if (vis.width() > maxImg.width() || vis.height() > maxImg.height()) {
                vis.scale(maxImg, Qt::KeepAspectRatio);
            } else if (vis.width() < 200 && vis.height() < 200) {
                // Tiny images: scale up to a legible minimum instead of capping
                // at 2x (a 4x4 image used to end up 8x8 and collapse the card).
                const qreal s = qMax(180.0 / qMax(1, vis.width()),
                                     120.0 / qMax(1, vis.height()));
                vis = QSize(qMax(1, int(vis.width() * s)),
                            qMax(1, int(vis.height() * s)));
                if (vis.width() > maxImg.width() || vis.height() > maxImg.height())
                    vis.scale(maxImg, Qt::KeepAspectRatio);
            }
        }
        // Keep the card wide enough for the caption and the fixed-width button.
        const qreal cardW = qMin(r.width(), qMax(220.0, vis.width() + pad * 2.0));
        const qreal cardH = vis.height() + pad * 2.0 + capH + btnH + gap * 2.0;
        m_card = QRectF(r.center().x() - cardW * 0.5,
                        r.center().y() - cardH * 0.5,
                        cardW, cardH);
        m_captionBox = QRectF(m_card.left() + pad, m_card.top() + pad,
                              m_card.width() - pad * 2.0, capH);
        m_imageBox = QRectF(m_card.center().x() - vis.width() * 0.5,
                            m_captionBox.bottom() + gap,
                            vis.width(), vis.height());
        m_copyBtn = QRectF(m_card.center().x() - 64.0,
                           m_imageBox.bottom() + gap,
                           128.0, btnH);
    }

    IShelfPopupOwner *m_owner = nullptr;
    QImage m_image; // display-sized only; never the full-resolution image
    int m_origWidth = 0;
    int m_origHeight = 0;
    quint64 m_entryId = 0;
    QRectF m_card;
    QRectF m_captionBox;
    QRectF m_imageBox;
    QRectF m_copyBtn;
    bool m_hotCopy = false;
    bool m_pressedCopy = false;
    bool m_copied = false;
};


#ifdef Q_OS_WIN
#  ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#    define DWMWA_WINDOW_CORNER_PREFERENCE 33
#  endif
#  ifndef DWMWA_BORDER_COLOR
#    define DWMWA_BORDER_COLOR 34
#  endif
#  ifndef DWMWA_COLOR_NONE
#    define DWMWA_COLOR_NONE 0xFFFFFFFE
#  endif
#  ifndef DWMWCP_ROUND
#    define DWMWCP_ROUND 2
#  endif
#endif

void applyShelfNativeDwmChrome(QWidget *w)
{
    // Win11 DWM draws a 1px rectangular border on Qt::Window that does not
    // follow the rounded corners. Clearing the border color removes that
    // square outline; keep ROUND so the window itself stays rounded.
#ifdef Q_OS_WIN
    if (!w)
        return;
    const HWND hwnd = reinterpret_cast<HWND>(w->winId());
    if (!hwnd)
        return;
    const COLORREF none = DWMWA_COLOR_NONE;
    DwmSetWindowAttribute(hwnd, DWMWA_BORDER_COLOR, &none, sizeof(none));
    const int pref = DWMWCP_ROUND;
    DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE,
                          &pref, sizeof(pref));
#else
    Q_UNUSED(w);
#endif
}

void setupShelfNativeWindow(QWidget *w, IShelfPopupOwner *owner, const QSize &size)
{
    // Ordinary light window with system title bar and close button, same
    // flags as abb4cb0 / the pre-float category and batch popups.
    w->setWindowFlags(Qt::Window | Qt::WindowTitleHint | Qt::WindowCloseButtonHint
                      | Qt::WindowStaysOnTopHint);
    w->setAttribute(Qt::WA_DeleteOnClose, true);
    w->setAttribute(Qt::WA_QuitOnClose, false);
    if (!qApp->windowIcon().isNull())
        w->setWindowIcon(qApp->windowIcon());
    w->setFixedSize(size);
    // setWindowFlags may recreate the HWND; apply DWM chrome on the live one.
    w->winId();
    applyShelfNativeDwmChrome(w);
    QScreen *screen = owner && owner->ownerScreen() ? owner->ownerScreen()
                                               : QGuiApplication::primaryScreen();
    const QRect geo = screen ? screen->availableGeometry() : QRect(0, 0, 960, 720);
    // Move explicitly before show(): this marks the window as positioned
    // (Qt::WA_Moved), so the native window is placed here before it becomes
    // visible instead of first appearing at the platform default position.
    int x = geo.center().x() - w->width() / 2;
    int y = geo.center().y() - w->height() / 2;
    x = qBound(geo.left(), x, qMax(geo.left(), geo.left() + geo.width() - w->width()));
    y = qBound(geo.top(), y, qMax(geo.top(), geo.top() + geo.height() - w->height()));
    w->move(x, y);
}

class ShelfIconButton final : public QPushButton
{
public:
    enum class Kind { Rename, Remove };

    ShelfIconButton(Kind kind, QWidget *parent)
        : QPushButton(parent)
        , m_kind(kind)
    {
        setFlat(true);
        setAutoDefault(false);
        setDefault(false);
        setFocusPolicy(Qt::NoFocus);
        setCursor(Qt::PointingHandCursor);
        setFixedSize(28, 28);
        setAttribute(Qt::WA_Hover, true);
        // Kill Fusion's default bezel. The icon and hover chrome are painted
        // below; no Unicode glyph and no persistent border.
        setStyleSheet(QStringLiteral(
            "QPushButton{background:transparent;border:none;padding:0px;margin:0px;}"));
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        const bool down = isDown();
        const bool hover = underMouse() || down;
        if (hover) {
            QPainterPath bg;
            bg.addRoundedRect(r, 7.0, 7.0);
            if (m_kind == Kind::Remove) {
                p.setPen(QPen(QColor(0xE6, 0xB5, 0xAA), 1.0));
                p.setBrush(down ? QColor(0xF5, 0xD4, 0xCE) : QColor(0xF9, 0xE2, 0xDE));
            } else {
                p.setPen(QPen(QColor(0xD9, 0xDE, 0xE7), 1.0));
                p.setBrush(down ? QColor(0xE0, 0xE4, 0xEC) : QColor(0xEB, 0xEE, 0xF4));
            }
            p.drawPath(bg);
        }
        const QColor ink = (m_kind == Kind::Remove && hover)
                               ? QColor(0x9B, 0x2C, 0x2C)
                               : QColor(0x6B, 0x73, 0x80);
        QPen ip(ink, 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        p.setPen(ip);
        p.setBrush(Qt::NoBrush);
        const QPointF c = r.center();
        if (m_kind == Kind::Rename) {
            // Linear pencil: 45-degree body, small tip, flat eraser.
            const QPointF d(0.7071, -0.7071);
            const QPointF n(0.7071, 0.7071);
            const QPointF tip = c + d * 6.2;
            const QPointF bodyEnd = c - d * 3.6;
            const QPointF eraser = c - d * 5.8;
            const qreal hw = 1.7;
            QPainterPath body;
            body.moveTo(bodyEnd + n * hw);
            body.lineTo(tip - d * 2.4 + n * hw);
            body.lineTo(tip);
            body.lineTo(tip - d * 2.4 - n * hw);
            body.lineTo(bodyEnd - n * hw);
            body.closeSubpath();
            p.drawPath(body);
            p.drawLine(eraser + n * hw, eraser - n * hw);
            p.drawLine(eraser + n * hw, bodyEnd + n * hw);
            p.drawLine(eraser - n * hw, bodyEnd - n * hw);
        } else {
            const qreal o = 4.6;
            p.drawLine(c + QPointF(-o, -o), c + QPointF(o, o));
            p.drawLine(c + QPointF(o, -o), c + QPointF(-o, o));
        }
    }

private:
    Kind m_kind;
};

class ShelfSearchPopup final : public QWidget
{
public:
    ShelfSearchPopup(const QVector<FileShelfItem> &items,
                     std::function<void(int)> onPick,
                     IShelfPopupOwner *owner,
                     const QSet<int> &allowed = QSet<int>(),
                     bool limitToAllowed = false)
        : QWidget(nullptr)
        , m_owner(owner)
        , m_items(items)
        , m_allowed(allowed)
        , m_limitToAllowed(limitToAllowed)
        , m_onPick(std::move(onPick))
    {
        setWindowTitle(shelfTr("搜索置物架", "Search Shelf"));
        setupShelfNativeWindow(this, owner, QSize(520, 460));

        auto *root = new QVBoxLayout(this);
        root->setContentsMargins(8, 8, 8, 8);
        root->setSpacing(0);
        auto *card = new ManageCard(this);
        root->addWidget(card, 1);

        auto *lay = new QVBoxLayout(card);
        lay->setContentsMargins(16, 10, 16, 16);
        lay->setSpacing(8);

        auto *title = new QLabel(shelfTr("搜索置物架", "Search Shelf"), card);
        title->setObjectName(QStringLiteral("ManageCardTitle"));
        lay->addWidget(title);

        m_edit = new QLineEdit(card);
        m_edit->setObjectName(QStringLiteral("ManagePath"));
        m_edit->setPlaceholderText(shelfTr("搜索文件名或路径…", "Search filename or path..."));
        connect(m_edit, &QLineEdit::textChanged, this, &ShelfSearchPopup::onTextChanged);
        lay->addWidget(m_edit);

        m_list = new QListWidget(card);
        m_list->setStyleSheet(QStringLiteral(
            "QListWidget{background:#FFFFFF;border:1px solid #D9DEE7;border-radius:8px;}"));
        m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        connect(m_list, &QListWidget::itemClicked, this, [this](QListWidgetItem *row) {
            if (row)
                pick(row);
        });
        lay->addWidget(m_list, 1);

        applyManageLightTheme(this);
        onTextChanged(QString());
        setFocusProxy(m_edit);
    }

    void showEvent(QShowEvent *event) override
    {
        QWidget::showEvent(event);
        applyShelfNativeDwmChrome(this);
        m_edit->setFocus();
    }

protected:
    void keyPressEvent(QKeyEvent *event) override
    {
        const int key = event->key();
        if (key == Qt::Key_Escape) {
            event->accept();
            close();
            return;
        }
        if (key == Qt::Key_Down || key == Qt::Key_Up) {
            const int n = m_list->count();
            if (n > 0) {
                int row = m_list->currentRow();
                row = (key == Qt::Key_Down) ? qMin(row + 1, n - 1)
                                            : qMax(row - 1, 0);
                m_list->setCurrentRow(row);
                m_list->scrollToItem(m_list->item(row));
            }
            event->accept();
            return;
        }
        if (key == Qt::Key_Return || key == Qt::Key_Enter) {
            if (m_list->currentRow() >= 0) {
                event->accept();
                pick(m_list->item(m_list->currentRow()));
                return;
            }
        }
        QWidget::keyPressEvent(event);
    }

    void closeEvent(QCloseEvent *event) override
    {
        if (m_owner) {
            IShelfPopupOwner *owner = m_owner;
            m_owner = nullptr;
            owner->onShelfSearchClosed(this);
        }
        QWidget::closeEvent(event);
    }

private:
    void pick(QListWidgetItem *row)
    {
        if (!row)
            return;
        const int real = row->data(Qt::UserRole).toInt();
        std::function<void(int)> cb = m_onPick;
        m_onPick = nullptr;
        close();
        if (cb)
            cb(real);
    }

    void onTextChanged(const QString &text)
    {
        m_list->clear();
        const QString q = text.trimmed();

        const auto addRow = [this](int i, const FileShelfItem &it) {
            const QString name = QFileInfo(it.path).fileName();
            auto *row = new QListWidgetItem(name.isEmpty() ? it.path : name);
            row->setData(Qt::UserRole, i);          // real index
            row->setToolTip(it.path);
            m_list->addItem(row);
        };

        // Pass 1: match file name only, so "src" finds the src folder itself
        // instead of every path under it.
        for (int i = 0; i < m_items.size(); ++i) {
            const FileShelfItem &it = m_items.at(i);
            if (it.invalid)
                continue;
            if (m_limitToAllowed && !m_allowed.contains(i))
                continue;
            if (!q.isEmpty() && !QFileInfo(it.path).fileName().contains(q, Qt::CaseInsensitive))
                continue;
            addRow(i, it);
        }

        // Pass 2: nothing matched by name — fall back to full path.
        if (m_list->count() == 0 && !q.isEmpty()) {
            for (int i = 0; i < m_items.size(); ++i) {
                const FileShelfItem &it = m_items.at(i);
                if (it.invalid)
                    continue;
                if (m_limitToAllowed && !m_allowed.contains(i))
                    continue;
                if (!it.path.contains(q, Qt::CaseInsensitive))
                    continue;
                addRow(i, it);
            }
        }

        if (m_list->count() > 0)
            m_list->setCurrentRow(0);
    }

    IShelfPopupOwner *m_owner = nullptr;
    QVector<FileShelfItem> m_items;
    QSet<int> m_allowed;
    bool m_limitToAllowed = false;
    std::function<void(int)> m_onPick;
    QLineEdit *m_edit = nullptr;
    QListWidget *m_list = nullptr;
};

class ShelfCategoryPopup final : public QWidget
{
public:
    ShelfCategoryPopup(const QStringList &categories,
                       const QString &active,
                       std::function<void(const QString &)> onSelect,
                       std::function<void(const QStringList &)> onBatchCreate,
                       std::function<void(const QString &, const QString &)> onRename,
                       std::function<void(const QString &)> onRemove,
                       IShelfPopupOwner *owner)
        : QWidget(nullptr)
        , m_owner(owner)
        , m_categories(categories)
        , m_active(active)
        , m_onSelect(std::move(onSelect))
        , m_onBatchCreate(std::move(onBatchCreate))
        , m_onRename(std::move(onRename))
        , m_onRemove(std::move(onRemove))
    {
        setWindowTitle(shelfTr("置物架分类", "Shelf Categories"));
        setupShelfNativeWindow(this, owner, QSize(400, 420));
        setMouseTracking(true);

        auto *root = new QVBoxLayout(this);
        root->setContentsMargins(8, 8, 8, 8);
        root->setSpacing(0);
        auto *card = new ManageCard(this);
        root->addWidget(card, 1);

        auto *lay = new QVBoxLayout(card);
        lay->setContentsMargins(16, 10, 16, 16);
        lay->setSpacing(8);

        auto *title = new QLabel(shelfTr("置物架分类", "Shelf Categories"), card);
        title->setObjectName(QStringLiteral("ManageCardTitle"));
        lay->addWidget(title);

        auto *usage = new QLabel(
            shelfTr("输入分类名，多个用逗号或空格分开，按回车或点「新建」。", "Enter category name(s) separated by comma or space, then press Enter or click Create."),
            card);
        usage->setObjectName(QStringLiteral("ManageCardHint"));
        usage->setWordWrap(true);
        lay->addWidget(usage);

        auto *inputRow = new QHBoxLayout();
        inputRow->setSpacing(8);
        m_edit = new QLineEdit(card);
        m_edit->setObjectName(QStringLiteral("ManagePath"));
        m_edit->setPlaceholderText(shelfTr("新建分类，多个用逗号/空格分隔", "New category (comma/space separated)"));
        m_edit->setFixedHeight(36);
        connect(m_edit, &QLineEdit::returnPressed, this, [this]() { submitEdit(); });
        m_create = new QPushButton(shelfTr("新建", "Create"), card);
        m_create->setCursor(Qt::PointingHandCursor);
        m_create->setDefault(true);
        m_create->setFixedSize(72, 36);
        connect(m_create, &QPushButton::clicked, this, [this]() { submitEdit(); });
        inputRow->addWidget(m_edit, 1);
        inputRow->addWidget(m_create);
        lay->addLayout(inputRow);

        m_list = new QListWidget(card);
        m_list->setFocusPolicy(Qt::NoFocus);
        m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        lay->addWidget(m_list, 1);

        rebuildList();
        setFocusProxy(m_edit);
        applyManageLightTheme(this);
    }

    void showEvent(QShowEvent *event) override
    {
        QWidget::showEvent(event);
        applyShelfNativeDwmChrome(this);
        m_edit->setFocus();
        m_edit->activateWindow();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.fillRect(rect(), QColor(QStringLiteral("#EEF1F6")));
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        if (event->key() == Qt::Key_Escape) {
            event->accept();
            close();
            return;
        }
        QWidget::keyPressEvent(event);
    }

    void closeEvent(QCloseEvent *event) override
    {
        if (m_owner) {
            IShelfPopupOwner *owner = m_owner;
            m_owner = nullptr;
            owner->onShelfCategoryClosed(this);
        }
        QWidget::closeEvent(event);
    }

    bool eventFilter(QObject *obj, QEvent *event) override
    {
        if (event->type() == QEvent::MouseButtonPress && !qobject_cast<QPushButton *>(obj)) {
            if (auto *item = itemFromWidget(obj)) {
                selectRow(m_list->row(item));
            }
        }
        return QWidget::eventFilter(obj, event);
    }

private:
    int rowCount() const { return 2 + m_categories.size(); }

    QString categoryAt(int row) const
    {
        if (row == 0)
            return QString();
        if (row == 1)
            return FileShelf::uncategorizedKey();
        const int i = row - 2;
        return (i >= 0 && i < m_categories.size()) ? m_categories.at(i) : QString();
    }

    QString displayAt(int row) const
    {
        if (row == 0)
            return QStringLiteral("全部");
        if (row == 1)
            return QStringLiteral("未分类");
        return categoryAt(row);
    }

    bool isCustom(int row) const { return row >= 2 && row < rowCount(); }

    QListWidgetItem *itemFromWidget(QObject *obj) const
    {
        QWidget *w = qobject_cast<QWidget *>(obj);
        while (w && m_list && w->parentWidget() != m_list->viewport())
            w = w->parentWidget();
        if (!w || !m_list)
            return nullptr;
        for (int i = 0; i < m_list->count(); ++i) {
            if (m_list->itemWidget(m_list->item(i)) == w)
                return m_list->item(i);
        }
        return nullptr;
    }

    void rebuildList()
    {
        m_list->clear();
        for (int i = 0; i < rowCount(); ++i)
            appendRow(i);
        if (m_list->count() > 0)
            m_list->scrollToItem(m_list->item(m_list->count() - 1),
                                 QAbstractItemView::PositionAtBottom);
        m_list->scrollToItem(m_list->item(0), QAbstractItemView::PositionAtTop);
        for (int i = 0; i < m_list->count(); ++i) {
            if (categoryAt(i) == m_active) {
                m_list->setCurrentRow(i);
                m_list->scrollToItem(m_list->item(i), QAbstractItemView::EnsureVisible);
                break;
            }
        }
    }

    void appendRow(int row)
    {
        auto *item = new QListWidgetItem();
        item->setSizeHint(QSize(0, 42));
        if (categoryAt(row) == m_active)
            item->setSelected(true);
        m_list->addItem(item);

        auto *cell = new QWidget(m_list);
        auto *rowLay = new QHBoxLayout(cell);
        // Extra right inset keeps the 28px icon buttons inside the list's
        // rounded clip; text buttons previously overflowed and were cut off.
        rowLay->setContentsMargins(8, 2, 12, 2);
        rowLay->setSpacing(4);
        auto *name = new QLabel(displayAt(row), cell);
        name->setStyleSheet(QStringLiteral(
            "QLabel{color:#1A1D22;background:transparent;"
            "font-family:'Microsoft YaHei UI';font-size:10.5pt;}"));
        rowLay->addWidget(name, 1);
        if (isCustom(row)) {
            auto *rename = new ShelfIconButton(ShelfIconButton::Kind::Rename, cell);
            auto *remove = new ShelfIconButton(ShelfIconButton::Kind::Remove, cell);
            rename->setToolTip(shelfTr("改名", "Rename"));
            remove->setToolTip(shelfTr("删除", "Delete"));
            const int captured = row;
            connect(rename, &QPushButton::clicked, this, [this, captured]() {
                beginRename(captured);
            });
            connect(remove, &QPushButton::clicked, this, [this, captured]() {
                removeRow(captured);
            });
            rowLay->addWidget(rename);
            rowLay->addWidget(remove);
        }
        name->installEventFilter(this);
        cell->installEventFilter(this);
        m_list->setItemWidget(item, cell);
    }

    void selectRow(int row)
    {
        if (row < 0 || row >= rowCount())
            return;
        const QString name = categoryAt(row);
        std::function<void(const QString &)> cb = m_onSelect;
        if (cb)
            cb(name);
        reloadFromOwner();
    }

    void beginRename(int row)
    {
        if (!isCustom(row))
            return;
        m_renameIndex = row;
        m_edit->setText(categoryAt(row));
        m_edit->setPlaceholderText(shelfTr("输入新名称，回车或点「确定」", "Enter new name, press Enter or click OK"));
        if (m_create)
            m_create->setText(shelfTr("确定", "OK"));
        m_edit->setFocus();
        m_edit->selectAll();
    }

    void removeRow(int row)
    {
        if (!isCustom(row))
            return;
        const QString name = categoryAt(row);
        if (QMessageBox::question(
                this, shelfTr("删除分类", "Delete Category"),
                shelfTr("删除分类「%1」？该分类下的文件会回到「未分类」。", "Delete category \"%1\"? Files in it will move to Uncategorized.").arg(name),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
            != QMessageBox::Yes)
            return;
        std::function<void(const QString &)> cb = m_onRemove;
        if (cb)
            cb(name);
        reloadFromOwner();
    }

    void reloadFromOwner()
    {
        if (!m_owner || !m_owner->ownerShelf())
            return;
        m_categories = m_owner->ownerShelf()->categories();
        m_active = m_owner->ownerShelf()->activeCategory();
        const int oldRename = m_renameIndex;
        rebuildList();
        if (oldRename >= 2 && oldRename < rowCount())
            m_renameIndex = oldRename;
        else if (m_renameIndex >= 0)
            resetCreateMode();
    }

    void submitEdit()
    {
        const QString text = m_edit->text().trimmed();
        if (text.isEmpty())
            return;
        if (m_renameIndex >= 0 && m_renameIndex < rowCount()) {
            const QString old = categoryAt(m_renameIndex);
            std::function<void(const QString &, const QString &)> cb = m_onRename;
            resetCreateMode();
            if (cb)
                cb(old, text);
            reloadFromOwner();
        } else {
            QString norm = text;
            norm.replace(QChar(0xFF0C), QLatin1Char(' '));
            norm.replace(QChar(0x3001), QLatin1Char(' '));
            norm.replace(QLatin1Char(','), QLatin1Char(' '));
            const QStringList names = norm.split(QLatin1Char(' '), Qt::SkipEmptyParts);
            std::function<void(const QStringList &)> cb = m_onBatchCreate;
            m_edit->clear();
            if (cb && !names.isEmpty())
                cb(names);
            reloadFromOwner();
        }
    }

    void resetCreateMode()
    {
        m_renameIndex = -1;
        m_edit->clear();
        m_edit->setPlaceholderText(shelfTr("新建分类，多个用逗号/空格分隔", "New category (comma/space separated)"));
        if (m_create)
            m_create->setText(shelfTr("新建", "Create"));
    }

    IShelfPopupOwner *m_owner = nullptr;
    QStringList m_categories;
    QString m_active;
    std::function<void(const QString &)> m_onSelect;
    std::function<void(const QStringList &)> m_onBatchCreate;
    std::function<void(const QString &, const QString &)> m_onRename;
    std::function<void(const QString &)> m_onRemove;
    QLineEdit *m_edit = nullptr;
    QPushButton *m_create = nullptr;
    QListWidget *m_list = nullptr;
    int m_renameIndex = -1;
};

// File-only batch popup: tick files (click anywhere on the row), then
// categorize or delete them in one shot. Kept separate from category
// management so the two entry points stay independent.
constexpr int kShelfBatchCheckedRole = Qt::UserRole + 3;

class ShelfBatchRowDelegate final : public QStyledItemDelegate
{
public:
    explicit ShelfBatchRowDelegate(QObject *parent = nullptr)
        : QStyledItemDelegate(parent) {}

    void paint(QPainter *p, const QStyleOptionViewItem &opt,
               const QModelIndex &index) const override
    {
        const QRect r = opt.rect;
        if (opt.state & QStyle::State_MouseOver) {
            p->save();
            p->setPen(Qt::NoPen);
            p->setBrush(QColor(QStringLiteral("#F2F4F8")));
            p->drawRoundedRect(r.adjusted(2, 1, -2, -1), 6.0, 6.0);
            p->restore();
        }

        const int box = 14;
        const QRect cb(r.left() + 8, r.center().y() - box / 2, box, box);
        p->save();
        const bool checked = index.data(kShelfBatchCheckedRole).toBool();
        p->setPen(QPen(QColor(QStringLiteral("#C5CAD3")), 1.0));
        p->setBrush(checked ? QColor(QStringLiteral("#3B82F6"))
                            : QColor(Qt::white));
        p->drawRoundedRect(cb, 3.0, 3.0);
        if (checked) {
            p->setPen(QPen(QColor(255, 255, 255), 1.8,
                           Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p->setBrush(Qt::NoBrush);
            p->drawLine(QPointF(cb.left() + 3.0, cb.center().y()),
                        QPointF(cb.center().x() - 0.5, cb.bottom() - 3.0));
            p->drawLine(QPointF(cb.center().x() - 0.5, cb.bottom() - 3.0),
                        QPointF(cb.right() - 3.0, cb.top() + 3.0));
        }
        p->restore();

        QFont f = opt.font;
#ifdef Q_OS_WIN
        f.setFamily(QStringLiteral("Microsoft YaHei UI"));
#endif
        p->setFont(f);
        const QFontMetrics fm(f);
        const QString name = index.data(Qt::DisplayRole).toString();
        const QString cat = index.data(Qt::UserRole + 2).toString();
        const int x0 = cb.right() + 10;
        const int right = r.right() - 8;
        const int catW = cat.isEmpty() ? 0 : fm.horizontalAdvance(cat);
        const int nameW = qMax(10, right - catW - 10 - x0);
        p->setPen(QColor(QStringLiteral("#1A1D22")));
        p->drawText(QRect(x0, r.top(), nameW, r.height()),
                    Qt::AlignVCenter | Qt::AlignLeft,
                    fm.elidedText(name, Qt::ElideMiddle, nameW));
        if (!cat.isEmpty()) {
            p->setPen(QColor(QStringLiteral("#6B7380")));
            p->drawText(QRect(right - catW, r.top(), catW, r.height()),
                        Qt::AlignVCenter | Qt::AlignRight, cat);
        }
    }
};

class ShelfFileBatchPopup final : public QWidget
{
public:
    ShelfFileBatchPopup(const QVector<FileShelfItem> &items,
                        const QStringList &categories,
                        std::function<void(const QVector<int> &, const QString &)> onCategorize,
                        std::function<void(const QVector<int> &)> onRemove,
                        IShelfPopupOwner *owner)
        : QWidget(nullptr)
        , m_owner(owner)
        , m_items(items)
        , m_onCategorize(std::move(onCategorize))
        , m_onRemove(std::move(onRemove))
    {
        setWindowTitle(shelfTr("批量处理文件", "Batch Manage Files"));
        setupShelfNativeWindow(this, owner, QSize(420, 470));
        setMouseTracking(true);

        const QString btnStyle = QStringLiteral(
            "QPushButton{color:#1A1D22;background:#F4F6FA;border:1px solid #D9DEE7;"
            "border-radius:8px;font-family:'Microsoft YaHei UI';font-size:9.5pt;padding:4px 10px;}"
            "QPushButton:hover{background:#EBEEF4;}"
            "QPushButton:pressed{background:#E0E4EC;}"
            "QPushButton:disabled{color:#8A93A0;background:#F4F6FA;border:1px solid #D9DEE7;}");
        const QString applyStyle = btnStyle + QStringLiteral(
            "QPushButton{background:#3B82F6;border:1px solid #2563EB;color:#FFFFFF;}"
            "QPushButton:hover{background:#2563EB;}"
            "QPushButton:pressed{background:#1D4ED8;}"
            "QPushButton:disabled{color:#8A93A0;background:#F4F6FA;border:1px solid #D9DEE7;}");
        const QString dangerStyle = btnStyle + QStringLiteral(
            "QPushButton{color:#C2563E;background:#FCEFEC;border:1px solid #E6B5AA;}"
            "QPushButton:hover{background:#F9E2DE;}"
            "QPushButton:pressed{background:#F5D4CE;}"
            "QPushButton:disabled{color:#8A93A0;background:#F4F6FA;border:1px solid #D9DEE7;}");
        const QString linkStyle = QStringLiteral(
            "QPushButton{color:#3B82F6;background:transparent;border:none;"
            "font-family:'Microsoft YaHei UI';font-size:9.5pt;}"
            "QPushButton:hover{color:#1D4ED8;}");

        auto *root = new QVBoxLayout(this);
        root->setContentsMargins(8, 8, 8, 8);
        root->setSpacing(0);
        auto *card = new ManageCard(this);
        root->addWidget(card, 1);

        auto *lay = new QVBoxLayout(card);
        lay->setContentsMargins(16, 10, 16, 16);
        lay->setSpacing(8);

        auto *title = new QLabel(shelfTr("批量处理文件", "Batch Manage Files"), card);
        title->setObjectName(QStringLiteral("ManageCardTitle"));
        lay->addWidget(title);

        auto *countRow = new QHBoxLayout();
        countRow->setSpacing(8);
        m_count = new QLabel(card);
        m_count->setStyleSheet(QStringLiteral(
            "QLabel{color:#FFFFFF;background:#3B82F6;border-radius:11px;"
            "font-family:'Microsoft YaHei UI';font-size:9.5pt;padding:2px 10px;"
            "qproperty-alignment:AlignCenter;}"));
        m_count->setAlignment(Qt::AlignCenter);
        m_clear = new QPushButton(shelfTr("清除选择", "Clear Selection"), card);
        m_clear->setFlat(true);
        m_clear->setCursor(Qt::PointingHandCursor);
        m_clear->setStyleSheet(linkStyle);
        countRow->addWidget(m_count, 0);
        countRow->addStretch(1);
        countRow->addWidget(m_clear, 0);
        lay->addLayout(countRow);

        m_search = new QLineEdit(card);
        m_search->setObjectName(QStringLiteral("ManagePath"));
        m_search->setPlaceholderText(shelfTr("搜索文件名…", "Search filename..."));
        connect(m_search, &QLineEdit::textChanged, this, [this]() { applySearchFilter(); });
        lay->addWidget(m_search);

        auto *filterRow = new QHBoxLayout();
        filterRow->setSpacing(8);
        m_selectAll = new QPushButton(shelfTr("全选当前视图", "Select All"), card);
        m_selectAll->setFlat(true);
        m_selectAll->setCursor(Qt::PointingHandCursor);
        m_selectAll->setStyleSheet(linkStyle);
        m_filter = new QComboBox(card);
        m_filter->addItem(shelfTr("全部文件", "All Files"), QString());
        m_filter->addItem(QStringLiteral("未分类"), FileShelf::uncategorizedKey());
        for (const QString &c : categories)
            m_filter->addItem(c, c);
        connect(m_filter, &QComboBox::currentIndexChanged, this, [this]() {
            fillRows();
            resetDeleteConfirm();
        });
        filterRow->addWidget(m_selectAll, 0);
        filterRow->addStretch(1);
        filterRow->addWidget(m_filter, 0);
        lay->addLayout(filterRow);

        m_fileList = new QListWidget(card);
        m_fileList->setItemDelegate(new ShelfBatchRowDelegate(m_fileList));
        m_fileList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_fileList->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        connect(m_fileList, &QListWidget::itemClicked, this, [this](QListWidgetItem *row) {
            if (!row)
                return;
            row->setData(kShelfBatchCheckedRole,
                         !row->data(kShelfBatchCheckedRole).toBool());
            resetDeleteConfirm();
            updateUiState();
        });
        fillRows();
        lay->addWidget(m_fileList, 1);

        auto *actionRow = new QHBoxLayout();
        actionRow->setSpacing(8);
        auto *targetLab = new QLabel(shelfTr("归类到", "Move to"), card);
        m_target = new QComboBox(card);
        m_target->addItem(QStringLiteral("未分类"), QString());
        for (const QString &c : categories)
            m_target->addItem(c, c);
        m_apply = new QPushButton(shelfTr("归类", "Move"), card);
        m_remove = new QPushButton(shelfTr("删除", "Delete"), card);
        m_apply->setStyleSheet(applyStyle);
        m_remove->setStyleSheet(dangerStyle);
        m_apply->setCursor(Qt::PointingHandCursor);
        m_remove->setCursor(Qt::PointingHandCursor);
        m_apply->setFixedHeight(30);
        m_remove->setFixedHeight(30);
        m_apply->setMinimumWidth(88);
        m_remove->setMinimumWidth(88);
        actionRow->addWidget(targetLab, 0);
        actionRow->addWidget(m_target, 1);
        actionRow->addWidget(m_apply, 0);
        actionRow->addWidget(m_remove, 0);
        lay->addLayout(actionRow);

        m_confirmBar = new QFrame(card);
        m_confirmBar->setStyleSheet(QStringLiteral(
            "QFrame{background:#FCEFEC;border:1px solid #E6B5AA;border-radius:8px;}"));
        auto *confirmLay = new QHBoxLayout(m_confirmBar);
        confirmLay->setContentsMargins(10, 6, 8, 6);
        confirmLay->setSpacing(8);
        m_confirmLabel = new QLabel(m_confirmBar);
        m_confirmLabel->setStyleSheet(QStringLiteral(
            "QLabel{color:#C2563E;background:transparent;"
            "font-family:'Microsoft YaHei UI';font-size:9.5pt;}"));
        m_confirmCancel = new QPushButton(shelfTr("取消", "Cancel"), m_confirmBar);
        m_confirmOk = new QPushButton(shelfTr("确认删除", "Confirm Delete"), m_confirmBar);
        m_confirmCancel->setStyleSheet(btnStyle);
        m_confirmOk->setStyleSheet(dangerStyle);
        m_confirmCancel->setCursor(Qt::PointingHandCursor);
        m_confirmOk->setCursor(Qt::PointingHandCursor);
        m_confirmCancel->setFixedSize(68, 30);
        m_confirmOk->setFixedSize(86, 30);
        confirmLay->addWidget(m_confirmLabel, 1);
        confirmLay->addWidget(m_confirmCancel);
        confirmLay->addWidget(m_confirmOk);
        m_confirmBar->hide();
        lay->addWidget(m_confirmBar);

        m_confirmTimer = new QTimer(this);
        m_confirmTimer->setSingleShot(true);
        connect(m_confirmTimer, &QTimer::timeout, this, [this]() { resetDeleteConfirm(); });

        connect(m_clear, &QPushButton::clicked, this, [this]() { setAllChecked(false); });
        connect(m_selectAll, &QPushButton::clicked, this, [this]() {
            setAllChecked(!allChecked());
        });
        connect(m_apply, &QPushButton::clicked, this, [this]() {
            const QVector<int> indexes = checkedIndexes();
            if (indexes.isEmpty())
                return;
            const QString target = m_target->currentData().toString();
            std::function<void(const QVector<int> &, const QString &)> cb = m_onCategorize;
            if (cb)
                cb(indexes, target);
            resetDeleteConfirm();
            reloadFromOwner();
        });
        connect(m_remove, &QPushButton::clicked, this, [this]() {
            const QVector<int> indexes = checkedIndexes();
            if (indexes.isEmpty())
                return;
            if (!m_deleteArmed) {
                armDelete(indexes.size());
                return;
            }
            std::function<void(const QVector<int> &)> cb = m_onRemove;
            m_deleteArmed = false;
            m_confirmTimer->stop();
            if (cb)
                cb(indexes);
            resetDeleteConfirm();
            reloadFromOwner();
        });
        connect(m_confirmCancel, &QPushButton::clicked, this, [this]() { resetDeleteConfirm(); });
        connect(m_confirmOk, &QPushButton::clicked, this, [this]() {
            const QVector<int> indexes = checkedIndexes();
            if (indexes.isEmpty())
                return;
            std::function<void(const QVector<int> &)> cb = m_onRemove;
            m_deleteArmed = false;
            m_confirmTimer->stop();
            if (cb)
                cb(indexes);
            resetDeleteConfirm();
            reloadFromOwner();
        });

        setFocusProxy(m_search);
        updateUiState();
        applyManageLightTheme(this);
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.fillRect(rect(), QColor(QStringLiteral("#EEF1F6")));
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        if (event->key() == Qt::Key_Escape) {
            event->accept();
            close();
            return;
        }
        QWidget::keyPressEvent(event);
    }

    void showEvent(QShowEvent *event) override
    {
        QWidget::showEvent(event);
        applyShelfNativeDwmChrome(this);
        m_search->setFocus();
    }

    void closeEvent(QCloseEvent *event) override
    {
        if (m_owner) {
            IShelfPopupOwner *owner = m_owner;
            m_owner = nullptr;
            owner->onShelfFileBatchClosed(this);
        }
        QWidget::closeEvent(event);
    }

private:
    void fillRows()
    {
        m_fileList->clear();
        const QString filter = m_filter ? m_filter->currentData().toString() : QString();
        for (int i = 0; i < m_items.size(); ++i) {
            const FileShelfItem &it = m_items.at(i);
            const QString cat = it.category.isEmpty()
                                ? FileShelf::uncategorizedKey() : it.category;
            if (!filter.isEmpty() && cat != filter)
                continue;
            const QString name = QFileInfo(it.path).fileName();
            auto *row = new QListWidgetItem(name);
            row->setFlags(Qt::ItemIsEnabled);
            row->setData(Qt::UserRole, i);
            row->setData(Qt::UserRole + 2, cat);
            row->setData(kShelfBatchCheckedRole, false);
            row->setToolTip(it.path);
            row->setSizeHint(QSize(0, 32));
            m_fileList->addItem(row);
        }
        applySearchFilter();
    }

    void applySearchFilter()
    {
        const QString q = m_search->text().trimmed();
        for (int i = 0; i < m_fileList->count(); ++i) {
            QListWidgetItem *row = m_fileList->item(i);
            const bool hide = !q.isEmpty()
                              && !row->text().contains(q, Qt::CaseInsensitive);
            row->setHidden(hide);
            if (hide)
                row->setData(kShelfBatchCheckedRole, false);
        }
    }

    void reloadFromOwner()
    {
        if (!m_owner || !m_owner->ownerShelf())
            return;
        m_items = m_owner->ownerShelf()->items();
        fillRows();
        updateUiState();
    }

    QVector<int> checkedIndexes() const
    {
        QVector<int> indexes;
        for (int i = 0; i < m_fileList->count(); ++i) {
            QListWidgetItem *row = m_fileList->item(i);
            if (row->isHidden())
                continue;
            if (row->data(kShelfBatchCheckedRole).toBool())
                indexes.append(row->data(Qt::UserRole).toInt());
        }
        return indexes;
    }

    bool allChecked() const
    {
        int visible = 0;
        for (int i = 0; i < m_fileList->count(); ++i) {
            QListWidgetItem *row = m_fileList->item(i);
            if (row->isHidden())
                continue;
            ++visible;
            if (!row->data(kShelfBatchCheckedRole).toBool())
                return false;
        }
        return visible > 0;
    }

    void setAllChecked(bool checked)
    {
        for (int i = 0; i < m_fileList->count(); ++i) {
            QListWidgetItem *row = m_fileList->item(i);
            if (row->isHidden())
                continue;
            row->setData(kShelfBatchCheckedRole, checked);
        }
        resetDeleteConfirm();
        updateUiState();
    }

    void updateUiState()
    {
        const int n = checkedIndexes().size();
        m_selectAll->setText(allChecked() ? shelfTr("全不选", "Deselect All")
                                          : shelfTr("全选当前视图", "Select All"));
        m_count->setText(shelfTr("已选 %1 项", "%1 selected").arg(n));
        m_apply->setText(n > 0 ? shelfTr("归类 %1 项", "Move %1").arg(n)
                               : shelfTr("归类", "Move"));
        m_remove->setText(n > 0 ? shelfTr("删除 %1 项", "Delete %1").arg(n)
                                : shelfTr("删除", "Delete"));
        const bool has = n > 0;
        m_apply->setEnabled(has);
        m_remove->setEnabled(has);
    }

    void armDelete(int count)
    {
        m_deleteArmed = true;
        m_confirmLabel->setText(
            shelfTr("删除选中的 %1 项？不可撤销", "Delete %1 selected item(s)? This cannot be undone.").arg(count));
        m_confirmBar->show();
        m_confirmTimer->start(2500);
    }

    void resetDeleteConfirm()
    {
        m_deleteArmed = false;
        if (m_confirmTimer)
            m_confirmTimer->stop();
        if (m_confirmBar)
            m_confirmBar->hide();
    }

    IShelfPopupOwner *m_owner = nullptr;
    QVector<FileShelfItem> m_items;
    std::function<void(const QVector<int> &, const QString &)> m_onCategorize;
    std::function<void(const QVector<int> &)> m_onRemove;
    QComboBox *m_filter = nullptr;
    QLabel *m_count = nullptr;
    QPushButton *m_clear = nullptr;
    QLineEdit *m_search = nullptr;
    QPushButton *m_selectAll = nullptr;
    QComboBox *m_target = nullptr;
    QListWidget *m_fileList = nullptr;
    QPushButton *m_apply = nullptr;
    QPushButton *m_remove = nullptr;
    QFrame *m_confirmBar = nullptr;
    QLabel *m_confirmLabel = nullptr;
    QPushButton *m_confirmCancel = nullptr;
    QPushButton *m_confirmOk = nullptr;
    QTimer *m_confirmTimer = nullptr;
    bool m_deleteArmed = false;
};



} // namespace OurLandShelfUi