#pragma once

// ============================================================================
// AiChatPanel - the "AI" page of the right sidebar
// ============================================================================
// Follows the memo/notes pages of MarkdownNotesSidebar: the sidebar owns the
// page switch and this widget owns everything inside it.
//
// Behaviour that matters:
//   * Conversations belong to a document (docKey); several per document. The
//     list is grouped by document and switching documents swaps the space.
//   * A screenshot is added to the composer as a pending attachment, not sent
//     straight away: the user can capture several regions, type a question,
//     then send them together.
//   * Answers are Markdown rendered through MarkdownMath, so the LaTeX math
//     added for notes also works in replies.
//   * The transcript scrolls by touch drag on tablets; a QTextBrowser would
//     otherwise interpret the drag as a text selection.
// ============================================================================

#include <QElapsedTimer>
#include <QImage>
#include <QPoint>
#include <QStringList>
#include <QVector>
#include <QWidget>

#include "../../ai/AiTypes.h"

class AiClient;
class Document;
class QEvent;
class QFrame;
class QHBoxLayout;
class QLabel;
class QLineEdit;
class QPushButton;
class QScrollArea;
class QShowEvent;
class QTextBrowser;
class QTextEdit;
class QResizeEvent;
class QTimer;
class QVBoxLayout;
class AiMessageBubble;

class AiChatPanel : public QWidget {
    Q_OBJECT

public:
    explicit AiChatPanel(QWidget* parent = nullptr);
    ~AiChatPanel() override;

    /// Point the panel at the active document. Null = no document open.
    void setDocument(Document* document);

    void setDarkMode(bool darkMode);

    /// Focus the composed text field.
    void focusInput();

    /// Add a captured region to the composer's pending attachments. Nothing is
    /// sent until the user presses 发送, so several captures can be batched.
    void attachScreenshot(const QImage& image, int pageIndex = -1);

    /// Create + switch to a new conversation for the active document.
    void startNewConversation();

    bool isBusy() const;

signals:
    /// "存为笔记" was pressed. The window owns the document/LinkObject lookup
    /// and decides where the note lands; the panel only supplies the text.
    void storeNoteRequested(const QString& markdown);

    /// The camera button in the composer was pressed.
    void screenshotRequested();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;

private slots:
    void sendCurrentText();
    void onSendClicked();
    void onNewConversationClicked();
    void onConversationButtonClicked();
    void onChunkReceived(const QString& delta);
    void onRequestFinished(const QString& fullText);
    void onRequestFailed(const QString& message);
    void onRetrying(int attempt, int maxAttempts, const QString& reason);

private:
    // ---- construction ----
    void setupUi();
    void applyStyle();

    // ---- conversation lifecycle ----
    QString currentDocKey() const;
    QString currentDocName() const;
    void reloadConversationIndex();
    void switchConversation(const QString& id);
    void ensureConversationForDocument();
    void saveCurrentConversation();
    void refreshConversationList(const QString& filter = QString());
    void refreshConversationTitle();

    // ---- transcript ----
    void renderMessages();
    void appendMessageBubble(const AiMessage& message, bool streamingTail);
    AiMessageBubble* appendStreamingBubble();
    void updateStreamingBubble(const QString& fullText);
    void finishStreaming();
    void showEmptyState();

    // ---- request ----
    void startRequest();
    void setBusyUi(bool busy);
    void updateSendButton();
    void setStatus(const QString& text);

    // ---- helpers ----
    void storeAsNote(const QString& markdown);
    void showImageViewer(const QString& path);
    void scrollToBottom();
    QWidget* bubbleHost() const;

    // ---- pending screenshot attachments ----
    void rebuildAttachmentBar();

    // ---- touch scrolling (tablets) ----
    /// Which event stream owns the drag in progress. A finger is reported
    /// either as a real touch stream or as synthesized mouse events (Windows
    /// tablets use the latter); the two must not drive the scroll together.
    enum class TouchSource { None, TouchEvent, MouseEvent };

    bool handleTouchEvent(QEvent* event);
    void beginTouchScroll(const QPoint& globalPos, TouchSource source);
    void updateTouchScroll(const QPoint& globalPos);
    void endTouchScroll();

    /// Deliver a tap that was swallowed with the touch sequence as a normal
    /// mouse click, so links, images and buttons still respond to a finger.
    void sendTapAt(const QPoint& globalPos);

    /// Install this panel's gesture filter on every widget a transcript row is
    /// made of. The row's QTextBrowser hands its mouse input to a separate
    /// viewport widget, so filtering the browser alone never sees the drag.
    void installTranscriptFilters(AiMessageBubble* bubble);

    // ---- panning a formula wider than its column ----
    bool handleFormulaDrag(QObject* watched, QEvent* event);
    void resetFormulaDrag();

    Document*        m_document = nullptr;
    AiConversation   m_conversation;
    QVector<AiConversation> m_index;   ///< Metadata rows for the active document.
    AiClient*        m_client = nullptr;

    bool             m_darkMode = false;
    bool             m_streaming = false;
    /// Formula pixel size used by the last render, so a change to the setting
    /// (设置 → AI → 公式字号) can re-render the transcript on the next show.
    int              m_lastMathFontPx = 0;

    // header
    QPushButton* m_convButton = nullptr;
    QPushButton* m_newButton = nullptr;
    QFrame*      m_convPopup = nullptr;
    QLineEdit*   m_convSearch = nullptr;
    QWidget*     m_convListHost = nullptr;
    QVBoxLayout* m_convListLayout = nullptr;

    // transcript
    QScrollArea* m_msgScroll = nullptr;
    QWidget*     m_msgHost = nullptr;
    QVBoxLayout* m_msgLayout = nullptr;
    AiMessageBubble* m_streamingBubble = nullptr;
    QTimer*      m_streamTimer = nullptr;
    QTimer*      m_layoutRefreshTimer = nullptr;  ///< Coalesced bubble re-flow.
    QString      m_streamText;

    // touch scrolling
    QTimer*      m_kineticTimer = nullptr;
    QElapsedTimer m_touchClock;
    QPoint       m_touchPress;
    int          m_touchScrollStart = 0;
    qreal        m_touchVelocity = 0.0;
    bool         m_touchActive = false;
    bool         m_touchMoved = false;
    TouchSource  m_touchSource = TouchSource::None;

    // Panning a formula that is wider than its column.
    bool          m_draggingFormula = false;
    QString       m_dragFormulaLatex;
    qreal         m_dragStartOffset = 0.0;
    qreal         m_dragMaxOffset = 0.0;
    int           m_dragStartX = 0;
    QTextBrowser* m_dragFormulaBody = nullptr;

    // composer
    QTextEdit*   m_input = nullptr;
    QPushButton* m_shotButton = nullptr;
    QPushButton* m_sendButton = nullptr;
    QLabel*      m_statusLabel = nullptr;
    QLabel*      m_hintLabel = nullptr;

    // Screenshots captured but not sent yet (file names in the conversation's
    // images dir). Cleared on send; the bar above the input shows them.
    QStringList  m_pendingImages;
    QWidget*     m_attachBar = nullptr;
    QHBoxLayout* m_attachLayout = nullptr;
};
