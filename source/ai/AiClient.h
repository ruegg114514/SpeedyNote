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
// ============================================================================

#include <QByteArray>
#include <QObject>
#include <QString>

#include "AiTypes.h"

class QNetworkAccessManager;
class QNetworkReply;

class AiClient : public QObject {
    Q_OBJECT

public:
    explicit AiClient(QObject* parent = nullptr);
    ~AiClient() override;

    bool isBusy() const { return m_reply != nullptr; }

    /// POST the whole conversation. Deltas arrive through chunkReceived().
    void send(const AiConversation& conversation);

    /// Abort the in-flight request; no finished()/failed() follows.
    void abort();

signals:
    void chunkReceived(const QString& delta);
    void finished(const QString& fullText);
    void failed(const QString& message);

private slots:
    void onReadyRead();
    void onReplyFinished();

private:
    QByteArray buildBody(const AiConversation& conversation) const;
    void handleSseLine(const QByteArray& line);
    void finishSuccess();
    void finishFailure(const QString& message);
    QString normalizedUrl(const QString& baseUrl) const;

    QNetworkAccessManager* m_nam = nullptr;
    QNetworkReply*         m_reply = nullptr;
    QByteArray             m_buffer;
    QString                m_text;
    bool                   m_streaming = false;
    bool                   m_finished = false;
};
