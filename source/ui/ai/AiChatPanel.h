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
//   * A screenshot goes straight to the model: the caller passes the image to
//     askScreenshot(), which appends it to the conversation and fires the
//     request immediately (no attachment tray, per the design review).
//   * Answers are Markdown rendered through MarkdownMath, so the LaTeX math
//     added for notes also works in replies.
// ============================================================================

#include <QImage>
#include <QVector>
#include <QWidget>

#include "../../ai/AiTypes.h"

class AiClient;
class Document;
class QFrame;
class QLabel;
class QLineEdit;
class QPushButton;
class QScrollArea;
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

    /// Focus the composed text field (after a screenshot is sent).
    void focusInput();

    /// Send a captured region as the next user turn, immediately.
    void askScreenshot(const QImage& image, int pageIndex = -1);

    /// Create + switch to a new conversation for the active document.
    void startNewConversation();

    bool isBusy() const;

signals:
    /// A "存为笔记" write completed; the window may refresh its note tree.
    void noteStored(const QString& path);

    /// The camera button in the composer was pressed.
    void screenshotRequested();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private slots:
    void sendCurrentText();
    void onSendClicked();
    void onNewConversationClicked();
    void onConversationButtonClicked();
    void onChunkReceived(const QString& delta);
    void onRequestFinished(const QString& fullText);
    void onRequestFailed(const QString& message);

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

    Document*        m_document = nullptr;
    AiConversation   m_conversation;
    QVector<AiConversation> m_index;   ///< Metadata rows for the active document.
    AiClient*        m_client = nullptr;

    bool             m_darkMode = false;
    bool             m_streaming = false;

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
    QString      m_streamText;

    // composer
    QTextEdit*   m_input = nullptr;
    QPushButton* m_shotButton = nullptr;
    QPushButton* m_sendButton = nullptr;
    QLabel*      m_statusLabel = nullptr;
    QLabel*      m_hintLabel = nullptr;
};
