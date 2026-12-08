#include "AiChatPanel.h"

#include "../../ai/AiClient.h"
#include "../../ai/AiSettings.h"
#include "../../ai/AiStore.h"
#include "../../core/Document.h"
#include "../../text/MarkdownMath.h"
#include "../../text/MathTextObject.h"
#include "../../text/MathTextSettings.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QCursor>
#include <QDateTime>
#include <QDialog>
#include <QFileInfo>
#include <QFontMetrics>
#include <QFrame>
#include <QHBoxLayout>
#include <QHash>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLayoutItem>
#include <QLineEdit>
#include <QMenu>
#include <QPalette>
#include <QMessageBox>
#include <QPixmap>
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
#include <QPointingDevice>
#endif
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QSizePolicy>
#include <QStyle>
#include <QTextBrowser>
#include <QTextBlock>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextEdit>
#include <QTextLayout>
#include <QTextLine>
#include <QAbstractTextDocumentLayout>
#include <QTimer>
#include <QTouchEvent>
#include <QtMath>
#include <QUuid>
#include <QVBoxLayout>
#include <QVariant>
#include <QMouseEvent>

#include <functional>

// ============================================================================
// AiMessageBubble - one transcript row
// ============================================================================
// A plain QFrame (no Q_OBJECT): children are wired with lambdas by the panel,
// which keeps the class out of moc and makes the bubble cheap to rebuild when
// the conversation is re-rendered.
// ============================================================================
class AiMessageBubble : public QFrame {
public:
    AiMessageBubble(bool isUser, bool darkMode, QWidget* parent = nullptr)
        : QFrame(parent), m_isUser(isUser) {
        setObjectName(QStringLiteral("AiBubble"));
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);

        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(10, 8, 10, 8);
        root->setSpacing(6);

        m_header = new QLabel(this);
        m_header->setObjectName(QStringLiteral("AiBubbleHeader"));
        root->addWidget(m_header);

        m_imagesHost = new QWidget(this);
        m_imagesLayout = new QHBoxLayout(m_imagesHost);
        m_imagesLayout->setContentsMargins(0, 0, 0, 0);
        m_imagesLayout->setSpacing(6);
        m_imagesHost->hide();
        root->addWidget(m_imagesHost);

        m_body = new QTextBrowser(this);
        m_body->setObjectName(QStringLiteral("AiBubbleBody"));
        m_body->setFrameShape(QFrame::NoFrame);
        m_body->setOpenExternalLinks(true);
        // Links stay tappable; text selection is off because on a tablet the
        // drag that should scroll the transcript would start a selection
        // instead. Copying is available from the bubble's 复制 button.
        m_body->setTextInteractionFlags(Qt::LinksAccessibleByMouse);
        // Take touch events directly: on Android/Qt the drag is often delivered
        // as QTouchEvent and never synthesized into a mouse press, so a filter
        // that only looks at mouse events never fires.
        m_body->setAttribute(Qt::WA_AcceptTouchEvents, true);
        m_body->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_body->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_body->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        root->addWidget(m_body);

        m_footer = new QWidget(this);
        m_footerLayout = new QHBoxLayout(m_footer);
        m_footerLayout->setContentsMargins(0, 0, 0, 0);
        m_footerLayout->setSpacing(6);
        m_footerLayout->addStretch(1);
        m_footer->hide();
        root->addWidget(m_footer);

        // Empty until content arrives. Without this a fresh bubble reserves
        // QTextBrowser's default sizeHint as blank space (visible during
        // streaming and, before the hide() fix, after a transcript rebuild).
        m_body->setFixedHeight(0);
        m_body->installEventFilter(this);
    }

    void applyTheme(bool darkMode) {
        m_darkMode = darkMode;
        const QString bubble = m_isUser
            ? (darkMode ? QStringLiteral("#243b3a") : QStringLiteral("#eef6f6"))
            : (darkMode ? QStringLiteral("#2b3136") : QStringLiteral("#ffffff"));
        const QString border = m_isUser
            ? (darkMode ? QStringLiteral("#31514f") : QStringLiteral("#d5e9e7"))
            : (darkMode ? QStringLiteral("#3a4248") : QStringLiteral("#e5e7eb"));
        setStyleSheet(QStringLiteral(
            "QFrame#AiBubble { background: %1; border: 1px solid %2; border-radius: 10px; }"
            "QTextBrowser#AiBubbleBody { background: transparent; border: none; }"
            "QPushButton { border: none; background: transparent; color: %3; font-size: 11px; }"
            "QPushButton:hover { color: %4; }")
            .arg(bubble, border,
                 darkMode ? QStringLiteral("#8fb7b3") : QStringLiteral("#5b8d88"),
                 darkMode ? QStringLiteral("#c9e7e4") : QStringLiteral("#0e7f7a")));

        QPalette palette = m_body->palette();
        const QColor text = darkMode ? QColor(QStringLiteral("#e6e6e6"))
                                     : QColor(QStringLiteral("#1d2939"));
        palette.setColor(QPalette::Text, text);
        palette.setColor(QPalette::WindowText, text);
        m_body->setPalette(palette);
    }

    void setRole(const QString& role, const QString& time) {
        m_header->setText(time.isEmpty()
                              ? role
                              : QStringLiteral("%1 · %2").arg(role, time));
    }

    void setStreaming(bool streaming) {
        m_streaming = streaming;
        if (streaming) {
            m_header->setText(QStringLiteral("AI · %1").arg(tr("正在回答…")));
        }
    }

    void setMarkdown(const QString& markdown, const QColor& textColor, int fontPx) {
        // A reply that ends in a run of newlines turns into empty paragraphs,
        // which the document still lays out and the height then accounts for.
        // Trimming the tail is the cheap half of the fix; adjustBodyHeight()
        // also stops counting trailing blank blocks.
        QString text = markdown;
        while (!text.isEmpty() && text.at(text.size() - 1).isSpace())
            text.chop(1);

        m_markdown = text;
        m_markdownColor = textColor;
        m_markdownFontPx = fontPx;
        m_hasMarkdown = true;
        // Only formulas care about the column width; plain text just re-wraps
        // on its own. Knowing this up front is what keeps a long transcript
        // from re-parsing every message whenever the panel is resized.
        m_markdownHasMath = text.contains(QLatin1Char('$'))
            || text.contains(QLatin1String("\\("))
            || text.contains(QLatin1String("\\["));
        renderMarkdown();
    }

    void setPlainError(const QString& text) {
        m_hasMarkdown = false;
        m_body->setPlainText(text);
        adjustBodyHeight();
    }

    void addImage(const QString& path, std::function<void()> onClick) {
        const QPixmap pixmap(path);
        if (pixmap.isNull()) return;

        auto* label = new QLabel(m_imagesHost);
        label->setCursor(Qt::PointingHandCursor);
        label->setPixmap(pixmap.scaled(m_isUser ? QSize(180, 130) : QSize(120, 90),
                                       Qt::KeepAspectRatio, Qt::SmoothTransformation));
        label->setStyleSheet(QStringLiteral("border: 1px solid #c8d3d3; border-radius: 6px;"));
        label->setToolTip(tr("点击查看原图"));
        // QLabel has no clicked() signal; a small event filter-free approach:
        // the panel installs the handler through a mouse event filter on this
        // label, which is simpler than a dedicated widget class.
        label->installEventFilter(this);
        m_imageClicks.insert(label, onClick);
        m_imagesLayout->addWidget(label);
        m_imagesHost->show();
    }

    void addFooterButton(const QString& text, std::function<void()> onClick) {
        auto* button = new QPushButton(text, m_footer);
        button->setCursor(Qt::PointingHandCursor);
        button->setFlat(true);
        QObject::connect(button, &QPushButton::clicked, this,
                         [onClick]() { if (onClick) onClick(); });
        m_footerLayout->addWidget(button);
        m_footer->show();
    }

    void resetFooter() {
        while (QLayoutItem* item = m_footerLayout->takeAt(0)) {
            if (item->widget()) item->widget()->deleteLater();
            delete item;
        }
        m_footerLayout->addStretch(1);
        m_footer->hide();
    }

    /// Best estimate of the text column this bubble will get. Zero means "no
    /// idea yet": the object handler then keeps natural formula sizes, and the
    /// first real resize re-renders with the actual width.
    int bodyWidth() const {
        const int viewport = m_body->viewport()->width();
        if (viewport > 0) return viewport;
        if (const QWidget* host = parentWidget(); host && host->width() > 200)
            return host->width() - 40;
        return 0;
    }

    void renderMarkdown() {
        QFont font = m_body->font();
        font.setPixelSize(m_markdownFontPx);
        m_body->setFont(font);
        m_body->document()->setDefaultFont(font);

        MarkdownMath::Options options;
        // Formulas are drawn at a multiple of the body size: a Latin formula's
        // x-height is about half a CJK glyph's visual height, so matching the
        // nominal size reads as "too small". Tunable in 设置 → AI.
        options.fontPx = mathTextSettings().fontPxFor(m_markdownFontPx);
        options.color = m_markdownColor;
        options.dpr = devicePixelRatioF();
        // A formula wider than the column keeps its natural size and scrolls
        // inside its own box: the text keeps wrapping normally and the bubble
        // never scrolls sideways. Callers that cannot scroll opt out with false.
        options.allowOverflow = true;

        m_body->setLineWrapMode(QTextEdit::WidgetWidth);

        const int width = bodyWidth() > 0 ? bodyWidth() : 300;
        m_lastRenderWidth = width;

        const qreal required = MarkdownMath::renderIntoDocument(
            m_body->document(), m_markdown, options, width);

        if (required > 0.0) {
            m_body->document()->setTextWidth(qCeil(required));
            m_body->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        } else {
            m_body->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        }
        m_requiredWidth = required;

        adjustBodyHeight();
    }

    /// Qt only asks the object handler for its size while shaping a document,
    /// and it does not re-shape on a width change alone. Re-render once per
    /// width change so formulas are refitted to the new column.
    ///
    /// Re-rendering is a full QTextDocument rebuild, so it is skipped when it
    /// cannot change anything: messages without formulas only need the cheap
    /// height pass, and a sub-pixel width change cannot alter the fit.
    void requestReflow() {
        if (!m_hasMarkdown) return;
        if (!m_markdownHasMath) {
            adjustBodyHeight();
            return;
        }
        const int width = bodyWidth();
        if (m_lastRenderWidth > 0 && qAbs(width - m_lastRenderWidth) < 3) {
            adjustBodyHeight();
            return;
        }
        if (m_reflowPending) return;
        m_reflowPending = true;
        QTimer::singleShot(0, this, [this]() {
            m_reflowPending = false;
            if (m_hasMarkdown) renderMarkdown();
        });
    }

    void adjustBodyHeight() {
        const int width = bodyWidth() > 0 ? bodyWidth() : 300;

        // Keep the document width in step with the column. Only a formula that
        // had to keep its natural size may keep the document wider; otherwise
        // a stale width from the first (pre-layout) render would make the
        // document wrap at the wrong place and reserve far too much height.
        const qreal target = m_requiredWidth > 0.0
            ? qMax<qreal>(m_requiredWidth, width)
            : qreal(width);

        QTextDocument* doc = m_body->document();
        if (qAbs(doc->textWidth() - target) > 0.5)
            doc->setTextWidth(target);

        // Trailing empty blocks are laid out but draw nothing, and a document
        // laid out at the wrong width reports more height than its content.
        // Both showed up as a large blank area under a short reply, so the
        // height is taken from the bottom of the last line that actually
        // carries something — the bubble ends where the text ends.
        qreal contentHeight = doc->size().height();
        QTextBlock last = doc->lastBlock();
        while (last.isValid() && last.text().trimmed().isEmpty()
               && last.previous().isValid()) {
            last = last.previous();
        }
        if (last.isValid() && doc->documentLayout()) {
            const QRectF blockRect = doc->documentLayout()->blockBoundingRect(last);
            if (blockRect.isValid()) {
                qreal bottom = blockRect.top();
                if (QTextLayout* layout = last.layout();
                    layout && layout->lineCount() > 0) {
                    const QTextLine line = layout->lineAt(layout->lineCount() - 1);
                    bottom += line.y() + line.height();
                } else {
                    bottom += blockRect.height();
                }
                contentHeight = bottom + doc->documentMargin();
            }
        }

        const int height = qCeil(contentHeight) + 4;
        m_body->setFixedHeight(qMax(24, height));
    }

    bool isUser() const { return m_isUser; }
    QTextBrowser* body() const { return m_body; }
    bool isStreaming() const { return m_streaming; }

    /// Asked before a release is treated as an image click. The panel sets it:
    /// a release that ends a scroll drag must not open the screenshot under the
    /// finger. The drag has already scrolled the transcript by then, so the
    /// press position is long gone.
    std::function<bool()> isDragging;

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (watched == m_body && event->type() == QEvent::Resize && m_hasMarkdown) {
            const auto* resize = static_cast<QResizeEvent*>(event);
            if (resize->size().width() != resize->oldSize().width()) requestReflow();
        }
        if (event->type() == QEvent::MouseButtonRelease
            && !(isDragging && isDragging())) {
            const auto it = m_imageClicks.constFind(watched);
            if (it != m_imageClicks.constEnd() && it.value()) {
                it.value()();
                return true;
            }
        }
        return QFrame::eventFilter(watched, event);
    }

private:
    bool m_isUser = false;
    bool m_darkMode = false;
    bool m_streaming = false;
    QLabel* m_header = nullptr;
    QWidget* m_imagesHost = nullptr;
    QHBoxLayout* m_imagesLayout = nullptr;
    QTextBrowser* m_body = nullptr;
    QWidget* m_footer = nullptr;
    QHBoxLayout* m_footerLayout = nullptr;
    QHash<QObject*, std::function<void()>> m_imageClicks;

    // Kept so the bubble can re-render at a new width: the formula handler is
    // only consulted while the document is shaped.
    QString m_markdown;
    QColor m_markdownColor;
    int m_markdownFontPx = 18;
    bool m_hasMarkdown = false;
    bool m_reflowPending = false;
    // Guards the expensive re-render in requestReflow(): only a message that
    // actually contains math, at a meaningfully different width, needs it.
    bool m_markdownHasMath = false;
    int  m_lastRenderWidth = 0;
    // Document width the last render asked for on behalf of a too-wide
    // formula; 0 when the document simply tracks the column.
    qreal m_requiredWidth = 0.0;
};

// ============================================================================
// AiChatPanel
// ============================================================================

namespace {
constexpr int kBodyFontPx = 18;
constexpr int kComposerHeight = 64;

QString clockText(qint64 ms) {
    if (ms <= 0) return QString();
    return QDateTime::fromMSecsSinceEpoch(ms).toString(QStringLiteral("HH:mm"));
}
}  // namespace

AiChatPanel::AiChatPanel(QWidget* parent)
    : QWidget(parent) {
    m_client = new AiClient(this);
    connect(m_client, &AiClient::chunkReceived, this, &AiChatPanel::onChunkReceived);
    connect(m_client, &AiClient::finished, this, &AiChatPanel::onRequestFinished);
    connect(m_client, &AiClient::failed, this, &AiChatPanel::onRequestFailed);
    connect(m_client, &AiClient::retrying, this, &AiChatPanel::onRetrying);

    m_streamTimer = new QTimer(this);
    m_streamTimer->setInterval(80);
    connect(m_streamTimer, &QTimer::timeout, this, [this]() {
        if (!m_streamingBubble) return;
        const QColor color = m_darkMode ? QColor(QStringLiteral("#e6e6e6"))
                                        : QColor(QStringLiteral("#1d2939"));
        m_streamingBubble->setMarkdown(m_streamText, color, kBodyFontPx);
        scrollToBottom();
    });

    setupUi();
    applyStyle();
    m_lastMathFontPx = mathTextSettings().fontPxFor(kBodyFontPx);

    // Kinetic tail for touch scrolling: the drag itself is applied directly to
    // the scrollbar, this timer only carries the momentum after release.
    m_kineticTimer = new QTimer(this);
    m_kineticTimer->setInterval(16);
    connect(m_kineticTimer, &QTimer::timeout, this, [this]() {
        if (!m_msgScroll) return;
        QScrollBar* bar = m_msgScroll->verticalScrollBar();
        if (!bar) return;
        const int delta = qRound(m_touchVelocity * m_kineticTimer->interval());
        if (delta == 0) {
            m_kineticTimer->stop();
            return;
        }
        const int before = bar->value();
        bar->setValue(before + delta);
        if (bar->value() == before) {   // hit an end
            m_kineticTimer->stop();
            return;
        }
        m_touchVelocity *= 0.92;
        if (qAbs(m_touchVelocity) < 0.05) m_kineticTimer->stop();
    });
}

AiChatPanel::~AiChatPanel() = default;

// ============================================================================
// UI
// ============================================================================

void AiChatPanel::setupUi() {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // ---- header: conversation switcher + new ----
    auto* header = new QWidget(this);
    auto* headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(10, 2, 10, 8);
    headerLayout->setSpacing(6);

    m_convButton = new QPushButton(header);
    m_convButton->setObjectName(QStringLiteral("AiConvButton"));
    m_convButton->setToolTip(tr("切换会话（按文档分组）"));
    m_convButton->setMinimumHeight(32);

    m_newButton = new QPushButton(QStringLiteral("+"), header);
    m_newButton->setObjectName(QStringLiteral("AiNewButton"));
    m_newButton->setFixedSize(32, 32);
    m_newButton->setToolTip(tr("新建会话"));

    headerLayout->addWidget(m_convButton, 1);
    headerLayout->addWidget(m_newButton);
    root->addWidget(header);

    // ---- conversation popup ----
    m_convPopup = new QFrame(this);
    m_convPopup->setObjectName(QStringLiteral("AiConvPopup"));
    m_convPopup->hide();
    auto* popupLayout = new QVBoxLayout(m_convPopup);
    popupLayout->setContentsMargins(8, 8, 8, 8);
    popupLayout->setSpacing(6);

    m_convSearch = new QLineEdit(m_convPopup);
    m_convSearch->setObjectName(QStringLiteral("AiConvSearch"));
    m_convSearch->setPlaceholderText(tr("搜索会话…"));
    popupLayout->addWidget(m_convSearch);

    auto* listScroll = new QScrollArea(m_convPopup);
    listScroll->setWidgetResizable(true);
    listScroll->setFrameShape(QFrame::NoFrame);
    m_convListHost = new QWidget(listScroll);
    m_convListLayout = new QVBoxLayout(m_convListHost);
    m_convListLayout->setContentsMargins(0, 0, 0, 0);
    m_convListLayout->setSpacing(2);
    m_convListLayout->addStretch(1);
    listScroll->setWidget(m_convListHost);
    popupLayout->addWidget(listScroll, 1);

    // ---- transcript ----
    m_msgScroll = new QScrollArea(this);
    m_msgScroll->setWidgetResizable(true);
    m_msgScroll->setFrameShape(QFrame::NoFrame);
    m_msgScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_msgHost = new QWidget(m_msgScroll);
    m_msgLayout = new QVBoxLayout(m_msgHost);
    m_msgLayout->setContentsMargins(10, 2, 10, 8);
    m_msgLayout->setSpacing(10);
    m_msgLayout->addStretch(1);
    m_msgScroll->setWidget(m_msgHost);
    // Tablets: a drag over the transcript must scroll it, not select text in
    // the bubbles. The panel filters the synthesized mouse events itself.
    m_msgScroll->viewport()->installEventFilter(this);
    m_msgHost->installEventFilter(this);
    m_msgScroll->viewport()->setAttribute(Qt::WA_AcceptTouchEvents, true);
    m_msgHost->setAttribute(Qt::WA_AcceptTouchEvents, true);
    root->addWidget(m_msgScroll, 1);

    // ---- composer ----
    auto* composer = new QWidget(this);
    auto* composerLayout = new QVBoxLayout(composer);
    composerLayout->setContentsMargins(10, 6, 10, 8);
    composerLayout->setSpacing(6);

    // Pending screenshots sit above the input until the message is sent, so
    // several captures can be batched into one question.
    m_attachBar = new QWidget(composer);
    m_attachBar->setObjectName(QStringLiteral("AiAttachBar"));
    m_attachLayout = new QHBoxLayout(m_attachBar);
    m_attachLayout->setContentsMargins(0, 0, 0, 0);
    m_attachLayout->setSpacing(6);
    m_attachLayout->addStretch(1);
    m_attachBar->hide();
    composerLayout->addWidget(m_attachBar);

    m_input = new QTextEdit(composer);
    m_input->setObjectName(QStringLiteral("AiInput"));
    m_input->setPlaceholderText(tr("问点什么，或先截图…"));
    m_input->setAcceptRichText(false);
    m_input->setFixedHeight(kComposerHeight);
    m_input->installEventFilter(this);
    composerLayout->addWidget(m_input);

    auto* actions = new QHBoxLayout();
    actions->setContentsMargins(0, 0, 0, 0);
    actions->setSpacing(6);

    m_shotButton = new QPushButton(composer);
    m_shotButton->setObjectName(QStringLiteral("AiIconButton"));
    m_shotButton->setFixedSize(34, 34);
    m_shotButton->setToolTip(tr("截图加入待发送（可连续截多张再一起发）"));
    m_shotButton->setText(QStringLiteral("⌾"));

    m_sendButton = new QPushButton(tr("发送"), composer);
    m_sendButton->setObjectName(QStringLiteral("AiSendButton"));
    m_sendButton->setFixedHeight(34);

    actions->addWidget(m_shotButton);
    actions->addStretch(1);
    actions->addWidget(m_sendButton);
    composerLayout->addLayout(actions);

    m_statusLabel = new QLabel(composer);
    m_statusLabel->setObjectName(QStringLiteral("AiStatus"));
    composerLayout->addWidget(m_statusLabel);

    root->addWidget(composer);

    // ---- wiring ----
    connect(m_convButton, &QPushButton::clicked, this, &AiChatPanel::onConversationButtonClicked);
    connect(m_newButton, &QPushButton::clicked, this, &AiChatPanel::onNewConversationClicked);
    connect(m_sendButton, &QPushButton::clicked, this, &AiChatPanel::onSendClicked);
    connect(m_shotButton, &QPushButton::clicked, this, [this]() { emit screenshotRequested(); });
    connect(m_input, &QTextEdit::textChanged, this, &AiChatPanel::updateSendButton);
    connect(m_convSearch, &QLineEdit::textChanged, this,
            [this](const QString& text) { refreshConversationList(text); });

    updateSendButton();
    setStatus(tr("未配置模型 · 设置 → AI 里填写接口、模型和 Key"));
}

void AiChatPanel::applyStyle() {
    const QString bg = m_darkMode ? QStringLiteral("#2a2f33") : QStringLiteral("#ffffff");
    const QString text = m_darkMode ? QStringLiteral("#e6e6e6") : QStringLiteral("#374151");
    const QString border = m_darkMode ? QStringLiteral("#3a4248") : QStringLiteral("#e5e7eb");
    const QString inputBg = m_darkMode ? QStringLiteral("#22272b") : QStringLiteral("#ffffff");
    const QString muted = m_darkMode ? QStringLiteral("#9aa3a3") : QStringLiteral("#98a2a2");

    setStyleSheet(QStringLiteral(
        "QPushButton#AiConvButton { text-align: left; padding: 0 10px;"
        "  border: 1px solid %2; border-radius: 9px; background: %1; color: %3; font-size: 12.5px; }"
        "QPushButton#AiConvButton:hover { background: %4; }"
        "QPushButton#AiNewButton { border: 1px solid %2; border-radius: 9px; background: %1;"
        "  color: %3; font-size: 16px; }"
        "QPushButton#AiNewButton:hover { background: %4; }"
        "QFrame#AiConvPopup { background: %1; border: 1px solid %2; border-radius: 12px; }"
        "QLineEdit#AiConvSearch { border: 1px solid %2; border-radius: 8px; padding: 4px 8px;"
        "  font-size: 12px; color: %3; background: %4; }"
        "QTextEdit#AiInput { border: 1px solid %2; border-radius: 10px; padding: 6px 8px;"
        "  background: %5; color: %3; font-size: 13px; }"
        "QTextEdit#AiInput:focus { border-color: #12b3ad; }"
        "QPushButton#AiIconButton { border: 1px solid %2; border-radius: 10px; background: %1;"
        "  color: %3; font-size: 16px; }"
        "QPushButton#AiIconButton:hover { background: %4; }"
        "QPushButton#AiSendButton { background: #12b3ad; color: #ffffff; border: none;"
        "  border-radius: 9px; padding: 0 14px; font-weight: 600; }"
        "QPushButton#AiSendButton:hover { background: #0e968f; }"
        "QPushButton#AiSendButton:disabled { background: #c3cccc; }"
        "QPushButton#AiSendButton[busy=\"true\"] { background: #e05b5b; }"
        "QLabel#AiStatus { color: %6; font-size: 10.5px; }"
        "QWidget#AiAttachBar { background: transparent; }"
        "QLabel#AiAttachThumb { border: 1px solid %2; border-radius: 8px;"
        "  background: %1; padding: 1px; }")
        .arg(bg, border, text,
             m_darkMode ? QStringLiteral("#343a3f") : QStringLiteral("#f2f5f5"),
             inputBg, muted));
}

void AiChatPanel::setDarkMode(bool darkMode) {
    if (m_darkMode == darkMode) return;
    m_darkMode = darkMode;
    applyStyle();
    renderMessages();
}

void AiChatPanel::focusInput() {
    if (m_input) {
        m_input->setFocus();
        m_input->moveCursor(QTextCursor::End);
    }
}

bool AiChatPanel::isBusy() const {
    return m_streaming || (m_client && m_client->isBusy());
}

QWidget* AiChatPanel::bubbleHost() const {
    return m_msgHost;
}

// ============================================================================
// Document / conversation lifecycle
// ============================================================================

QString AiChatPanel::currentDocKey() const {
    if (!m_document) return QStringLiteral("__none__");
    const QString bundle = m_document->bundlePath();
    if (!bundle.isEmpty()) return bundle;
    return QStringLiteral("session:") + QString::number(quintptr(m_document), 16);
}

QString AiChatPanel::currentDocName() const {
    if (!m_document) return tr("未打开的文档");
    const QString bundle = m_document->bundlePath();
    if (!bundle.isEmpty()) return QFileInfo(bundle).baseName();
    return tr("未保存的笔记");
}

void AiChatPanel::setDocument(Document* document) {
    if (m_document == document) return;

    saveCurrentConversation();
    m_document = document;
    m_conversation = AiConversation();
    // Pending captures belong to the previous conversation's images dir.
    m_pendingImages.clear();
    rebuildAttachmentBar();

    reloadConversationIndex();
    if (!m_index.isEmpty()) {
        switchConversation(m_index.first().id);
    } else {
        ensureConversationForDocument();
        refreshConversationTitle();
        renderMessages();
    }
}

void AiChatPanel::reloadConversationIndex() {
    m_index.clear();
    const QString docKey = currentDocKey();
    for (const AiConversation& conversation : AiStore::instance().loadIndex()) {
        if (conversation.docKey == docKey) m_index.append(conversation);
    }
}

void AiChatPanel::ensureConversationForDocument() {
    if (m_conversation.isValid() && m_conversation.docKey == currentDocKey()) return;

    AiConversation conversation;
    conversation.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    conversation.docKey = currentDocKey();
    conversation.docName = currentDocName();
    conversation.title = tr("新会话");
    conversation.created = conversation.updated = QDateTime::currentMSecsSinceEpoch();
    m_conversation = conversation;

    AiStore::instance().save(m_conversation);
    reloadConversationIndex();
}

void AiChatPanel::saveCurrentConversation() {
    if (!m_conversation.isValid()) return;
    m_conversation.updated = QDateTime::currentMSecsSinceEpoch();
    AiStore::instance().save(m_conversation);
    reloadConversationIndex();
}

void AiChatPanel::switchConversation(const QString& id) {
    if (id == m_conversation.id) {
        m_convPopup->hide();
        return;
    }
    saveCurrentConversation();
    const AiConversation conversation = AiStore::instance().load(id);
    if (!conversation.isValid()) return;
    m_conversation = conversation;
    m_convPopup->hide();
    // Captures are stored per conversation, so they do not follow a switch.
    m_pendingImages.clear();
    rebuildAttachmentBar();
    refreshConversationTitle();
    renderMessages();
}

void AiChatPanel::startNewConversation() {
    saveCurrentConversation();
    AiConversation conversation;
    conversation.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    conversation.docKey = currentDocKey();
    conversation.docName = currentDocName();
    conversation.title = tr("新会话");
    conversation.created = conversation.updated = QDateTime::currentMSecsSinceEpoch();
    m_conversation = conversation;
    AiStore::instance().save(m_conversation);
    reloadConversationIndex();
    refreshConversationTitle();
    renderMessages();
    focusInput();
}

void AiChatPanel::refreshConversationTitle() {
    if (!m_convButton) return;
    const QString title = m_conversation.title.isEmpty() ? tr("新会话") : m_conversation.title;
    m_convButton->setText(QStringLiteral("%1  ▾").arg(title));
}

void AiChatPanel::refreshConversationList(const QString& filter) {
    if (!m_convListLayout) return;

    while (QLayoutItem* item = m_convListLayout->takeAt(0)) {
        if (QWidget* widget = item->widget()) {
            // deleteLater() alone leaves the widget visible until the event
            // loop runs, so a rebuilt transcript kept the old bubble's blank
            // rectangle around. Hide first, then delete.
            widget->hide();
            widget->deleteLater();
        }
        delete item;
    }

    const QString needle = filter.trimmed().toLower();
    const QVector<AiConversation> all = AiStore::instance().loadIndex();

    auto addGroupLabel = [this](const QString& text) {
        auto* label = new QLabel(text, m_convListHost);
        label->setStyleSheet(QStringLiteral(
            "color: #9aa3a3; font-size: 10px; padding: 6px 6px 2px 6px;"));
        m_convListLayout->addWidget(label);
    };

    auto addConversationButton = [this](const AiConversation& conversation, bool current) {
        auto* button = new QPushButton(m_convListHost);
        button->setCursor(Qt::PointingHandCursor);
        button->setText(QStringLiteral("%1   ·   %2")
                            .arg(conversation.title.isEmpty() ? tr("新会话") : conversation.title,
                                 clockText(conversation.updated)));
        button->setStyleSheet(QStringLiteral(
            "QPushButton { text-align: left; padding: 6px 8px; border: none; border-radius: 7px;"
            "  background: %1; color: %2; font-size: 12px; }"
            "QPushButton:hover { background: %3; }")
            .arg(current ? QStringLiteral("#e7f5f4") : QStringLiteral("transparent"),
                 m_darkMode ? QStringLiteral("#e6e6e6") : QStringLiteral("#374151"),
                 m_darkMode ? QStringLiteral("#343a3f") : QStringLiteral("#f2f5f5")));
        button->setContextMenuPolicy(Qt::CustomContextMenu);
        const QString id = conversation.id;
        connect(button, &QPushButton::clicked, this, [this, id]() { switchConversation(id); });
        connect(button, &QWidget::customContextMenuRequested, this,
                [this, id, button](const QPoint&) {
                    QMenu menu(this);
                    QAction* rename = menu.addAction(tr("重命名"));
                    QAction* remove = menu.addAction(tr("删除会话"));
                    QAction* chosen = menu.exec(QCursor::pos());
                    if (chosen == rename) {
                        const AiConversation conversation = AiStore::instance().load(id);
                        bool ok = false;
                        const QString text = QInputDialog::getText(
                            this, tr("重命名会话"), tr("标题:"), QLineEdit::Normal,
                            conversation.title, &ok);
                        if (ok && !text.trimmed().isEmpty()) {
                            AiConversation copy = conversation;
                            copy.title = text.trimmed();
                            copy.updated = QDateTime::currentMSecsSinceEpoch();
                            AiStore::instance().save(copy);
                            if (m_conversation.id == id) m_conversation.title = copy.title;
                            refreshConversationTitle();
                            refreshConversationList(m_convSearch->text());
                        }
                    } else if (chosen == remove) {
                        if (QMessageBox::question(this, tr("删除会话"),
                                                  tr("删除这条会话及其截图？"))
                            == QMessageBox::Yes) {
                            AiStore::instance().remove(id);
                            if (m_conversation.id == id) {
                                m_conversation = AiConversation();
                                reloadConversationIndex();
                                if (!m_index.isEmpty()) switchConversation(m_index.first().id);
                                else {
                                    ensureConversationForDocument();
                                    refreshConversationTitle();
                                    renderMessages();
                                }
                            } else {
                                reloadConversationIndex();
                            }
                            refreshConversationList(m_convSearch->text());
                        }
                    }
                    Q_UNUSED(button);
                });
        m_convListLayout->addWidget(button);
    };

    int shown = 0;
    const QString docKey = currentDocKey();
    addGroupLabel(tr("当前文档 · %1").arg(currentDocName()));
    for (const AiConversation& conversation : all) {
        if (conversation.docKey != docKey) continue;
        if (!needle.isEmpty()
            && !conversation.title.toLower().contains(needle)) continue;
        addConversationButton(conversation, conversation.id == m_conversation.id);
        ++shown;
    }
    if (shown == 0) {
        auto* empty = new QLabel(tr("这个文档还没有会话"), m_convListHost);
        empty->setStyleSheet(QStringLiteral("color: #9aa3a3; font-size: 12px; padding: 10px;"));
        m_convListLayout->addWidget(empty);
    }

    int otherShown = 0;
    for (const AiConversation& conversation : all) {
        if (conversation.docKey == docKey) continue;
        if (!needle.isEmpty()
            && !conversation.title.toLower().contains(needle)) continue;
        if (otherShown == 0) addGroupLabel(tr("其他文档（打开后可用）"));
        auto* label = new QLabel(QStringLiteral("%1 · %2")
                                     .arg(conversation.title,
                                          conversation.docName.isEmpty()
                                              ? tr("其他文档") : conversation.docName),
                                 m_convListHost);
        label->setStyleSheet(QStringLiteral("color: #8a9595; font-size: 11px; padding: 4px 8px;"));
        label->setToolTip(tr("会话属于另一个文档，打开该文档后即可继续"));
        m_convListLayout->addWidget(label);
        ++otherShown;
    }

    m_convListLayout->addStretch(1);
}

// ============================================================================
// Transcript
// ============================================================================

void AiChatPanel::showEmptyState() {
    while (QLayoutItem* item = m_msgLayout->takeAt(0)) {
        if (QWidget* widget = item->widget()) {
            // deleteLater() alone leaves the widget visible until the event
            // loop runs, so a rebuilt transcript kept the old bubble's blank
            // rectangle around. Hide first, then delete.
            widget->hide();
            widget->deleteLater();
        }
        delete item;
    }
    auto* empty = new QLabel(tr("向 AI 提问吧\n点 ⌾ 截图会加入待发送"), m_msgHost);
    empty->setAlignment(Qt::AlignCenter);
    empty->setStyleSheet(QStringLiteral("color: #9aa3a3; font-size: 12px; line-height: 1.8;"));
    m_msgLayout->addStretch(1);
    m_msgLayout->addWidget(empty);
    m_msgLayout->addStretch(1);
}

void AiChatPanel::renderMessages() {
    // The bubbles below are about to be destroyed; a drag in progress points
    // into one of them.
    resetFormulaDrag();
    if (m_touchActive || (m_kineticTimer && m_kineticTimer->isActive())) {
        // The widget that owned the gesture is being rebuilt: drop it instead
        // of leaving the state latched on a deleted bubble.
        m_touchActive = false;
        m_touchMoved = false;
        m_touchSource = TouchSource::None;
        if (m_kineticTimer) m_kineticTimer->stop();
    }

    while (QLayoutItem* item = m_msgLayout->takeAt(0)) {
        if (QWidget* widget = item->widget()) {
            // deleteLater() alone leaves the widget visible until the event
            // loop runs, so a rebuilt transcript kept the old bubble's blank
            // rectangle around. Hide first, then delete.
            widget->hide();
            widget->deleteLater();
        }
        delete item;
    }
    m_streamingBubble = nullptr;

    if (m_conversation.messages.isEmpty()) {
        showEmptyState();
        return;
    }

    m_msgLayout->addStretch(1);
    for (const AiMessage& message : m_conversation.messages) {
        appendMessageBubble(message, false);
    }
    scrollToBottom();
}

void AiChatPanel::appendMessageBubble(const AiMessage& message, bool streamingTail) {
    auto* bubble = new AiMessageBubble(message.isUser(), m_darkMode, m_msgHost);
    bubble->applyTheme(m_darkMode);
    bubble->setRole(message.isUser() ? tr("你") : QStringLiteral("AI"),
                    clockText(message.time));

    const QColor textColor = m_darkMode ? QColor(QStringLiteral("#e6e6e6"))
                                        : QColor(QStringLiteral("#1d2939"));

    if (message.isUser()) {
        if (!message.text.isEmpty()) {
            bubble->setMarkdown(message.text, textColor, kBodyFontPx);
        } else {
            bubble->body()->setFixedHeight(0);   // image-only message
        }
        for (const QString& name : message.images) {
            const QString path = AiStore::instance().imagePath(m_conversation.id, name);
            bubble->addImage(path, [this, path]() { showImageViewer(path); });
        }
    } else if (message.failed) {
        bubble->setPlainError(message.text);
        bubble->addFooterButton(tr("重试"), [this]() { startRequest(); });
    } else {
        bubble->setMarkdown(message.text, textColor, kBodyFontPx);
        bubble->addFooterButton(tr("复制"), [message]() {
            QApplication::clipboard()->setText(message.text);
        });
        bubble->addFooterButton(tr("存为笔记"), [this, message]() {
            storeAsNote(message.text);
        });
    }
    if (streamingTail) bubble->setStreaming(true);

    // After the row is built, so every label, image and the body's viewport
    // exists and can carry the gesture filter.
    installTranscriptFilters(bubble);

    m_msgLayout->insertWidget(m_msgLayout->count() - 1, bubble);
}

AiMessageBubble* AiChatPanel::appendStreamingBubble() {
    auto* bubble = new AiMessageBubble(false, m_darkMode, m_msgHost);
    bubble->applyTheme(m_darkMode);
    bubble->setRole(QStringLiteral("AI"), clockText(QDateTime::currentMSecsSinceEpoch()));
    bubble->setStreaming(true);
    installTranscriptFilters(bubble);
    m_msgLayout->insertWidget(m_msgLayout->count() - 1, bubble);
    m_streamingBubble = bubble;
    scrollToBottom();
    return bubble;
}

void AiChatPanel::updateStreamingBubble(const QString& fullText) {
    if (!m_streamingBubble) return;
    const QColor color = m_darkMode ? QColor(QStringLiteral("#e6e6e6"))
                                    : QColor(QStringLiteral("#1d2939"));
    m_streamingBubble->setMarkdown(fullText, color, kBodyFontPx);
    scrollToBottom();
}

void AiChatPanel::finishStreaming() {
    m_streamTimer->stop();
    m_streamingBubble = nullptr;
    m_streaming = false;
    setBusyUi(false);
}

void AiChatPanel::scrollToBottom() {
    if (!m_msgScroll) return;
    // Don't fight a finger that is currently dragging the transcript (or the
    // momentum after it): auto-following would snap the row back out from under
    // the reader while a streaming reply keeps arriving.
    if (m_touchActive && m_touchMoved) return;
    if (m_kineticTimer && m_kineticTimer->isActive()) return;
    QScrollBar* bar = m_msgScroll->verticalScrollBar();
    if (bar) QTimer::singleShot(0, this, [bar]() { bar->setValue(bar->maximum()); });
}

// ============================================================================
// Sending
// ============================================================================

void AiChatPanel::updateSendButton() {
    const bool busy = isBusy();
    m_sendButton->setText(busy ? tr("停止") : tr("发送"));
    m_sendButton->setProperty("busy", busy);
    m_sendButton->style()->unpolish(m_sendButton);
    m_sendButton->style()->polish(m_sendButton);
    const bool hasText = !m_input->toPlainText().trimmed().isEmpty();
    // A screenshot-only message is valid: the client fills in the default
    // shot prompt when the text is empty.
    m_sendButton->setEnabled(busy || hasText || !m_pendingImages.isEmpty());
}

void AiChatPanel::onSendClicked() {
    if (isBusy()) {
        if (m_client) m_client->abort();
        finishStreaming();
        return;
    }
    sendCurrentText();
}

void AiChatPanel::sendCurrentText() {
    const QString text = m_input->toPlainText().trimmed();
    if (isBusy()) return;
    if (text.isEmpty() && m_pendingImages.isEmpty()) return;

    ensureConversationForDocument();

    AiMessage message;
    message.role = AiMessage::Role::User;
    message.text = text;
    message.images = m_pendingImages;
    message.time = QDateTime::currentMSecsSinceEpoch();
    m_conversation.messages.append(message);
    if (m_conversation.title == tr("新会话")) {
        m_conversation.title = text.isEmpty()
            ? tr("截图提问 · %1").arg(QDateTime::currentDateTime().toString("HH:mm"))
            : text.left(16);
    }
    m_input->clear();
    m_pendingImages.clear();
    rebuildAttachmentBar();

    saveCurrentConversation();
    refreshConversationTitle();
    renderMessages();
    startRequest();
}

void AiChatPanel::attachScreenshot(const QImage& image, int pageIndex) {
    Q_UNUSED(pageIndex);
    if (image.isNull()) return;

    // The file lives next to the conversation, so the conversation has to
    // exist before the image is saved.
    ensureConversationForDocument();
    const QString name = AiStore::instance().saveImage(m_conversation.id, image);
    if (name.isEmpty()) {
        setStatus(tr("截图保存失败，无法加入待发送"));
        return;
    }

    m_pendingImages << name;
    rebuildAttachmentBar();
    setStatus(tr("已加入 %1 张截图，输入问题后按「发送」").arg(m_pendingImages.size()));
    focusInput();
}

void AiChatPanel::rebuildAttachmentBar() {
    if (!m_attachBar || !m_attachLayout) return;

    // Drop the current thumbnails, keep the trailing stretch.
    while (m_attachLayout->count() > 1) {
        QLayoutItem* item = m_attachLayout->takeAt(0);
        if (QWidget* widget = item->widget()) widget->deleteLater();
        delete item;
    }

    for (int i = 0; i < m_pendingImages.size(); ++i) {
        const QString path = AiStore::instance().imagePath(
            m_conversation.id, m_pendingImages.at(i));
        auto* thumb = new QLabel(m_attachBar);
        thumb->setObjectName(QStringLiteral("AiAttachThumb"));
        thumb->setFixedSize(50, 50);
        thumb->setAlignment(Qt::AlignCenter);
        thumb->setPixmap(QPixmap(path).scaled(50, 50, Qt::KeepAspectRatio,
                                              Qt::SmoothTransformation));
        thumb->setCursor(Qt::PointingHandCursor);
        thumb->setToolTip(tr("点击移除这张截图"));
        thumb->setProperty("attachmentIndex", i);
        thumb->installEventFilter(this);
        m_attachLayout->insertWidget(m_attachLayout->count() - 1, thumb);
    }

    m_attachBar->setVisible(!m_pendingImages.isEmpty());
    updateSendButton();
}

void AiChatPanel::startRequest() {
    if (!aiSettings().isConfigured()) {
        setStatus(tr("未配置模型：设置 → AI 里填写接口、模型和 Key"));
        return;
    }
    if (m_client->isBusy()) m_client->abort();

    // A manual retry replaces the failed placeholder instead of stacking a new
    // answer under an error message.
    if (!m_conversation.messages.isEmpty()) {
        const AiMessage& last = m_conversation.messages.last();
        if (!last.isUser() && last.failed) m_conversation.messages.removeLast();
    }

    AiMessage placeholder;
    placeholder.role = AiMessage::Role::Assistant;
    placeholder.time = QDateTime::currentMSecsSinceEpoch();
    m_conversation.messages.append(placeholder);

    m_streamText.clear();
    m_streaming = true;
    setBusyUi(true);
    appendStreamingBubble();
    m_streamTimer->start();
    m_client->send(m_conversation);
}

void AiChatPanel::onChunkReceived(const QString& delta) {
    m_streamText += delta;
}

void AiChatPanel::onRequestFinished(const QString& fullText) {
    if (!m_conversation.messages.isEmpty()) {
        AiMessage& last = m_conversation.messages.last();
        if (!last.isUser()) {
            last.text = fullText;
            last.failed = false;
        }
    }
    finishStreaming();
    saveCurrentConversation();
    renderMessages();
    scrollToBottom();
}

void AiChatPanel::onRequestFailed(const QString& message) {
    if (!m_conversation.messages.isEmpty()) {
        AiMessage& last = m_conversation.messages.last();
        if (!last.isUser()) {
            last.text = message;
            last.failed = true;
        }
    }
    finishStreaming();
    saveCurrentConversation();
    renderMessages();
    scrollToBottom();
    setStatus(tr("请求失败：%1").arg(message.left(120)));
}

void AiChatPanel::onRetrying(int attempt, int maxAttempts, const QString& reason) {
    // The panel stays busy: the client is waiting to fire the next attempt.
    setStatus(tr("连接不稳定（%1），正在自动重试 %2/%3…")
                  .arg(reason)
                  .arg(attempt + 1)
                  .arg(maxAttempts));
}

void AiChatPanel::setBusyUi(bool busy) {
    m_input->setEnabled(!busy);
    m_shotButton->setEnabled(!busy);
    m_newButton->setEnabled(!busy);
    setStatus(busy ? tr("正在生成…")
                   : (aiSettings().isConfigured()
                          ? QStringLiteral("%1 · %2")
                                .arg(aiSettings().model, aiSettings().baseUrl)
                          : tr("未配置模型 · 设置 → AI 里填写接口、模型和 Key")));
    updateSendButton();
}

void AiChatPanel::setStatus(const QString& text) {
    if (m_statusLabel) m_statusLabel->setText(text);
}

// ============================================================================
// Notes / viewer
// ============================================================================

void AiChatPanel::storeAsNote(const QString& markdown) {
    if (markdown.trimmed().isEmpty()) return;
    // The window resolves the document and the LinkObject slot: a note is only
    // visible in the notes tree when it is attached to one, and the panel has
    // no access to the viewport selection.
    emit storeNoteRequested(markdown);
}

void AiChatPanel::showImageViewer(const QString& path) {
    if (path.isEmpty()) return;
    const QPixmap pixmap(path);
    if (pixmap.isNull()) return;

    QDialog dialog(this);
    dialog.setWindowTitle(tr("截图"));
    dialog.resize(760, 560);
    auto* layout = new QVBoxLayout(&dialog);
    auto* label = new QLabel(&dialog);
    label->setAlignment(Qt::AlignCenter);
    label->setPixmap(pixmap.scaled(QSize(720, 520), Qt::KeepAspectRatio,
                                   Qt::SmoothTransformation));
    layout->addWidget(label);
    dialog.exec();
}

// ============================================================================
// Slots / events
// ============================================================================

void AiChatPanel::onNewConversationClicked() {
    if (isBusy()) {
        setStatus(tr("请先停止当前回答"));
        return;
    }
    startNewConversation();
}

void AiChatPanel::onConversationButtonClicked() {
    const bool show = !m_convPopup->isVisible();
    if (show) {
        refreshConversationList(m_convSearch->text());
        m_convPopup->show();
        m_convPopup->raise();
    } else {
        m_convPopup->hide();
    }
}

bool AiChatPanel::eventFilter(QObject* watched, QEvent* event) {
    if (watched == m_input && event->type() == QEvent::KeyPress) {
        auto* key = static_cast<QKeyEvent*>(event);
        if ((key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter)
            && !(key->modifiers() & Qt::ShiftModifier)) {
            onSendClicked();
            return true;
        }
    }

    // Tapping a pending screenshot removes it. Only the release is consumed, so
    // the press and any touch stream keep flowing normally.
    const QVariant attachment = watched->property("attachmentIndex");
    if (attachment.isValid()) {
        if (event->type() == QEvent::MouseButtonRelease) {
            const int index = attachment.toInt();
            if (index >= 0 && index < m_pendingImages.size()) {
                m_pendingImages.removeAt(index);
                rebuildAttachmentBar();
            }
            return true;
        }
        return QWidget::eventFilter(watched, event);
    }

    if (handleFormulaDrag(watched, event)) return true;
    if (handleTouchEvent(event)) return true;

    return QWidget::eventFilter(watched, event);
}

// ============================================================================
// Panning a formula wider than its column
// ============================================================================
// Such a formula keeps its natural size and is clipped to a column-wide box, so
// it has to be draggable on its own. Dragging on it pans the formula; dragging
// anywhere else scrolls the transcript.

bool AiChatPanel::handleFormulaDrag(QObject* watched, QEvent* event) {
    // A QTextBrowser's mouse events go to its viewport (a separate widget),
    // while the touch stream goes to the browser itself. Accept either and
    // normalise the position to viewport coordinates, because that is what the
    // document cursor is laid out in.
    QTextBrowser* body = qobject_cast<QTextBrowser*>(watched);
    QWidget* surface = nullptr;
    if (body) {
        surface = body->viewport();
    } else if (auto* widget = qobject_cast<QWidget*>(watched)) {
        if (auto* parentBody = qobject_cast<QTextBrowser*>(widget->parentWidget())) {
            body = parentBody;
            surface = widget;
        }
    }
    if (!body || !surface) return false;

    if (event->type() == QEvent::MouseButtonPress) {
        auto* mouse = static_cast<QMouseEvent*>(event);
        if (mouse->button() != Qt::LeftButton) return false;

        const QPoint viewportPos = body->viewport()->mapFrom(surface, mouse->pos());
        QTextCursor cursor = body->cursorForPosition(viewportPos);
        const QTextCharFormat format = cursor.charFormat();
        if (format.objectType() != MathTextObject::objectType()) return false;

        const qreal natural = MathTextObject::formulaNaturalWidth(format);
        const int column = body->viewport()->width();
        if (natural <= qreal(column)) return false;  // fits: nothing to pan

        m_draggingFormula = true;
        m_dragFormulaBody = body;
        m_dragFormulaLatex = MathTextObject::formulaSource(format);
        m_dragStartOffset = MathTextObject::formulaOffset(m_dragFormulaLatex);
        m_dragMaxOffset = qMax<qreal>(0.0, natural - column);
        m_dragStartX = mouse->pos().x();
        return true;
    }

    // A formula that was being panned outlives a transcript rebuild only if the
    // release arrives; a stale one would block the next scroll.
    if (m_draggingFormula && m_dragFormulaBody != body) return false;

    if (event->type() == QEvent::MouseMove) {
        if (!m_draggingFormula) return false;
        auto* mouse = static_cast<QMouseEvent*>(event);
        const int dx = mouse->pos().x() - m_dragStartX;
        const qreal offset =
            qBound<qreal>(0.0, m_dragStartOffset - dx, m_dragMaxOffset);
        MathTextObject::setFormulaOffset(m_dragFormulaLatex, offset);
        body->viewport()->update();
        return true;
    }

    if (event->type() == QEvent::MouseButtonRelease && m_draggingFormula) {
        resetFormulaDrag();
        return true;
    }

    return false;
}

void AiChatPanel::resetFormulaDrag() {
    m_draggingFormula = false;
    m_dragFormulaBody = nullptr;
    m_dragFormulaLatex.clear();
    m_dragStartOffset = 0.0;
    m_dragMaxOffset = 0.0;
}

// ============================================================================
// Touch scrolling
// ============================================================================
// Qt Widgets does not scroll a QScrollArea from a touch drag on its own, and
// the project deliberately avoids QScroller (it oscillates against
// QTreeWidget/QListView on Android — see OutlinePanelTreeWidget). So the drag
// is applied to the scrollbar directly here, with a small kinetic tail.
//
// Two event streams have to be covered, because which one arrives depends on
// the platform and the driver:
//
//   * a real QTouchEvent stream — Android, and any widget that accepts touches;
//   * synthesized mouse events — Windows tablets, where a finger drag arrives
//     as a mouse press/move/release. On some Windows touch drivers those are
//     even flagged as "not synthesized", so the device type is consulted too.
//
// A pen or a real mouse keeps its normal meaning: only synthesized events and
// touch-screen/touch-pad devices start a drag.

namespace {
constexpr int kTouchDragSlop = 8;  // px a press may wander and still be a tap

QPoint globalPositionOf(const QMouseEvent* event) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    return event->globalPosition().toPoint();
#else
    return event->globalPos();
#endif
}

/// Whether this press should start a transcript drag. Real mouse input is left
/// alone (a desktop user scrolls with the wheel or the scrollbar), but finger
/// and pen input must scroll even when the platform reports it as a plain,
/// non-synthesized mouse event.
bool looksLikeFingerOrPen(const QMouseEvent* event) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    if (const QPointingDevice* device = event->pointingDevice()) {
        switch (device->type()) {
        case QPointingDevice::DeviceType::TouchScreen:
        case QPointingDevice::DeviceType::TouchPad:
            return true;
        default:
            break;
        }
    }
#endif
    return event->source() != Qt::MouseEventNotSynthesized;
}

bool isTouchStreamEvent(QEvent::Type type) {
    return type == QEvent::TouchBegin || type == QEvent::TouchUpdate
        || type == QEvent::TouchEnd || type == QEvent::TouchCancel;
}

// Qt 5 and 6 disagree on both the touch-point type and its accessor.
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
using TouchPointType = QEventPoint;
inline QList<TouchPointType> touchPointsOf(const QTouchEvent* event) {
    return event->points();
}
inline QPoint touchGlobalPos(const TouchPointType& point) {
    return point.globalPosition().toPoint();
}
#else
using TouchPointType = QTouchEvent::TouchPoint;
inline QList<TouchPointType> touchPointsOf(const QTouchEvent* event) {
    return event->touchPoints();
}
inline QPoint touchGlobalPos(const TouchPointType& point) {
    return point.globalPos();
}
#endif
}  // namespace

bool AiChatPanel::handleTouchEvent(QEvent* event) {
    if (!m_msgScroll || !m_kineticTimer) return false;

    // ---- finger drags that arrive as a real touch stream ------------------
    // Android, and Windows whenever the widget under the finger accepts touch
    // events (the transcript's viewport and host both do).
    if (isTouchStreamEvent(event->type())) {
        auto* touch = static_cast<QTouchEvent*>(event);
        const QList<TouchPointType> points = touchPointsOf(touch);
        if (points.isEmpty()) {
            // A cancelled sequence may arrive without points; do not leave the
            // drag latched as active.
            if (event->type() == QEvent::TouchCancel && m_touchActive)
                endTouchScroll();
            return false;
        }
        if (points.size() > 1) {  // pinch / two-finger: not a scroll
            if (m_touchActive) endTouchScroll();
            return false;
        }

        const QPoint pos = touchGlobalPos(points.first());
        if (event->type() == QEvent::TouchBegin) {
            m_kineticTimer->stop();
            beginTouchScroll(pos, TouchSource::TouchEvent);
            // Take the whole sequence, otherwise Qt also synthesizes a mouse
            // press for the same finger and the two fight over the scrollbar.
            // A tap is replayed as a click on release instead (sendTapAt).
            event->accept();
            return true;
        }
        if (!m_touchActive || m_touchSource != TouchSource::TouchEvent) return false;

        if (event->type() == QEvent::TouchUpdate) {
            if (!m_touchMoved) {
                if ((pos - m_touchPress).manhattanLength() < kTouchDragSlop)
                    return false;  // still a tap
                m_touchMoved = true;
            }
            updateTouchScroll(pos);
            event->accept();
            return true;
        }

        // TouchEnd / TouchCancel.
        const bool moved = m_touchMoved;
        const bool cancelled = event->type() == QEvent::TouchCancel;
        endTouchScroll();
        if (!moved && !cancelled) sendTapAt(pos);
        event->accept();
        return true;
    }

    // ---- finger drags that arrive as (synthesized) mouse events -----------
    // Windows tablets deliver a finger drag this way; the touch stream above is
    // not guaranteed to be generated for it.
    switch (event->type()) {
    case QEvent::MouseButtonPress: {
        auto* mouse = static_cast<QMouseEvent*>(event);
        if (mouse->button() != Qt::LeftButton) return false;
        // A touch stream already owns this gesture: the synthesized press is
        // the same finger and must not restart the drag from zero.
        if (m_touchActive && m_touchSource == TouchSource::TouchEvent) return false;
        if (!looksLikeFingerOrPen(mouse)) return false;
        m_kineticTimer->stop();
        beginTouchScroll(globalPositionOf(mouse), TouchSource::MouseEvent);
        return false;  // let the press through: taps still need to land
    }
    case QEvent::MouseMove: {
        if (!m_touchActive || m_touchSource != TouchSource::MouseEvent) return false;
        auto* mouse = static_cast<QMouseEvent*>(event);
        const QPoint global = globalPositionOf(mouse);
        if (!m_touchMoved) {
            if ((global - m_touchPress).manhattanLength() < kTouchDragSlop)
                return false;  // still a tap
            m_touchMoved = true;
        }
        updateTouchScroll(global);
        event->accept();
        return true;
    }
    case QEvent::MouseButtonRelease: {
        if (!m_touchActive || m_touchSource != TouchSource::MouseEvent) return false;
        const bool moved = m_touchMoved;
        endTouchScroll();
        return moved;  // a plain tap keeps its normal meaning
    }
    default:
        return false;
    }
}

void AiChatPanel::beginTouchScroll(const QPoint& globalPos, TouchSource source) {
    m_touchSource = source;
    m_touchActive = true;
    m_touchMoved = false;
    m_touchPress = globalPos;
    m_touchScrollStart = m_msgScroll->verticalScrollBar()->value();
    m_touchVelocity = 0.0;
    m_touchClock.start();
}

void AiChatPanel::updateTouchScroll(const QPoint& globalPos) {
    QScrollBar* bar = m_msgScroll->verticalScrollBar();
    const int before = bar->value();
    bar->setValue(m_touchScrollStart - (globalPos.y() - m_touchPress.y()));
    const int applied = bar->value() - before;

    const qint64 elapsed = m_touchClock.restart();
    if (elapsed > 0 && applied != 0) {
        const qreal instant = qreal(applied) / qreal(elapsed);
        m_touchVelocity = 0.35 * instant + 0.65 * m_touchVelocity;
    }
}

void AiChatPanel::endTouchScroll() {
    const bool keepKinetic = m_touchMoved && qAbs(m_touchVelocity) > 0.05;
    m_touchActive = false;
    m_touchMoved = false;
    m_touchSource = TouchSource::None;
    if (keepKinetic) m_kineticTimer->start();
}

void AiChatPanel::sendTapAt(const QPoint& globalPos) {
    // Accepting the touch sequence suppresses Qt's synthesized mouse events, so
    // a tap has to be replayed by hand or a finger would stop opening links,
    // screenshots and the 复制/存为笔记 buttons.
    QWidget* target = QApplication::widgetAt(globalPos);
    if (!target) return;
    const QPoint local = target->mapFromGlobal(globalPos);
    QMouseEvent press(QEvent::MouseButtonPress, local, globalPos, Qt::LeftButton,
                      Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(target, &press);
    QMouseEvent release(QEvent::MouseButtonRelease, local, globalPos, Qt::LeftButton,
                        Qt::NoButton, Qt::NoModifier);
    QCoreApplication::sendEvent(target, &release);
}

void AiChatPanel::installTranscriptFilters(AiMessageBubble* bubble) {
    if (!bubble) return;

    // The drag has to be caught where it starts. A QTextBrowser passes its
    // mouse input to its own viewport widget, so filtering the browser alone
    // never fires - which is exactly why a finger drag over an answer did
    // nothing on a tablet, while the gaps between bubbles scrolled fine.
    bubble->isDragging = [this]() { return m_touchMoved; };
    bubble->installEventFilter(this);
    const QList<QWidget*> parts = bubble->findChildren<QWidget*>();
    for (QWidget* part : parts) {
        // Buttons and scrollbars keep their own press/release pairing; eating a
        // release from them would leave them stuck in the pressed state.
        if (qobject_cast<QPushButton*>(part) || qobject_cast<QScrollBar*>(part))
            continue;
        part->installEventFilter(this);
    }
}

void AiChatPanel::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    if (m_convPopup) {
        const int width = qMax(220, this->width() - 20);
        m_convPopup->setGeometry(10, 44, width, qMin(340, qMax(160, height() - 140)));
    }

    // Re-flowing every bubble means one QTextDocument layout each, and a panel
    // resize fires many of these while the sidebar animates. Coalesce them
    // into a single pass per frame: opening the panel used to stall here.
    if (!m_layoutRefreshTimer) {
        m_layoutRefreshTimer = new QTimer(this);
        m_layoutRefreshTimer->setSingleShot(true);
        m_layoutRefreshTimer->setInterval(0);
        connect(m_layoutRefreshTimer, &QTimer::timeout, this, [this]() {
            for (int i = 0; i < m_msgLayout->count(); ++i) {
                if (auto* bubble = dynamic_cast<AiMessageBubble*>(m_msgLayout->itemAt(i)->widget()))
                    bubble->adjustBodyHeight();
            }
        });
    }
    m_layoutRefreshTimer->start();
}

void AiChatPanel::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);

    // Pick up a change to 设置 → AI → 公式字号 without a restart: the
    // transcript is rebuilt the next time the panel is shown.
    const int fontSize = mathTextSettings().fontPxFor(kBodyFontPx);
    if (fontSize != m_lastMathFontPx) {
        m_lastMathFontPx = fontSize;
        if (!m_conversation.messages.isEmpty()) renderMessages();
    }
}
