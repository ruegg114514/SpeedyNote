#pragma once

// ============================================================================
// AiClient - OpenAI-compatible chat client (streaming SSE or plain JSON)
// ============================================================================
// Deliberately provider-agnostic: any endpoint exposing /chat/completions
// works. Images from the conversation are inlined as base64 data URLs, which
// is what every vision-capable OpenAI-compatible API expects.
//
// The client never touches widgets. The panel owns the transcript, the client
// only turns one conversation into one request and streams deltas back.
//
// Retries: relay endpoints are flaky and rate limit, so a failed attempt is
// retried automatically with exponential backoff (and honours Retry-After) as
// long as nothing has been streamed yet — retrying mid-answer would duplicate
// text. After the last attempt the error surfaces to the panel as before.
// ============================================================================

#include <QByteArray>
#include <QObject>
#include <QString>

#include "AiTypes.h"

class QNetworkAccessManager;
class QNetworkReply;
class QTimer;

class AiClient : public QObject {
    Q_OBJECT

public:
    explicit AiClient(QObject* parent = nullptr);
    ~AiClient() override;

    /// True while a request is in flight, or while waiting to retry it.
    bool isBusy() const { return m_reply != nullptr || m_retryPending; }

    /// POST the whole conversation. Deltas arrive through chunkReceived().
    void send(const AiConversation& conversation);

    /// Abort the in-flight request and any pending retry.
    void abort();

signals:
    void chunkReceived(const QString& delta);
    void finished(const QString& fullText);
    void failed(const QString& message);

    /// An attempt failed with a retryable error; another will start shortly.
    /// @param attempt      Attempts made so far (1-based).
    /// @param maxAttempts  Total attempts allowed.
    /// @param reason       Short description for the panel's status line.
    void retrying(int attempt, int maxAttempts, const QString& reason);

private slots:
    void onReadyRead();
    void onReplyFinished();
    void startAttempt();

private:
    QByteArray buildBody(const AiConversation& conversation) const;
    void handleSseLine(const QByteArray& line);

    /**
     * @brief End a streaming answer without waiting for the connection to close.
     *
     * Some gateways never close an SSE response: after `data: [DONE]` they keep
     * the socket open (sometimes sending keep-alives forever), so
     * QNetworkReply::finished never arrives and the panel sits on "正在回答"
     * indefinitely. That is also what a max_tokens cut-off looks like when the
     * provider ends the stream without hanging up.
     *
     * Safe to call from the SSE line handler; the reply is disconnected and
     * aborted first so a late finished() cannot run the parse twice.
     */
    void completeStream();

    void finishSuccess();
    void finishFailure(const QString& message);
    QString normalizedUrl(const QString& baseUrl) const;

    /// HTTP status codes worth retrying: rate limiting and transient upstream
    /// failures. 4xx other than 429 means the request itself is wrong.
    static bool retryableStatus(int httpStatus);
    static bool retryableNetworkError(int networkError);

    /**
     * @brief Drop reasoning spans from a content delta stream.
     *
     * Several providers stream the model's chain of thought inside `content`
     * as "<think>...</think>" instead of the separate `reasoning_content`
     * field, which turned the panel into a wall of the model thinking out
     * loud. The tag may be split across two deltas, so a partial trailing tag
     * is held back until the next delta resolves it.
     *
     * @param flush True on the last call: also emit a held-back tail.
     */
    QString stripThinking(const QString& chunk, bool flush = false);

    QNetworkAccessManager* m_nam = nullptr;
    QNetworkReply*         m_reply = nullptr;
    QTimer*                m_retryTimer = nullptr;
    QTimer*                m_streamFiniTimer = nullptr;  ///< Grace after finish_reason.
    QTimer*                m_idleTimer = nullptr;        ///< Watchdog for a silent stream.
    QByteArray             m_buffer;
    QString                m_text;
    QString                m_thinkPending;   ///< Tail that may hold a split tag.
    QString                m_finishReason;   ///< "stop" / "length" / ...
    AiConversation         m_conversation;   ///< Kept so a retry can resend it.
    int                    m_attempt = 0;
    int                    m_maxAttempts = 3;
    bool                   m_retryPending = false;
    bool                   m_inThinking = false;
    bool                   m_streaming = false;
    bool                   m_finished = false;
};
