#include "AiClient.h"

#include "AiSettings.h"
#include "AiStore.h"

#include <QBuffer>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUrl>

namespace {

QByteArray imageAsBase64Png(const QString& path) {
    const QImage image(path);
    if (image.isNull()) return {};
    QByteArray bytes;
    QBuffer buffer(&bytes);
    if (!buffer.open(QIODevice::WriteOnly)) return {};
    if (!image.save(&buffer, "PNG")) return {};
    return bytes.toBase64();
}

QString contentToString(const QJsonValue& value) {
    if (value.isString()) return value.toString();
    if (!value.isArray()) return QString();
    // Some providers return the content as an array of typed parts.
    QString text;
    for (const QJsonValue& part : value.toArray()) {
        const QJsonObject obj = part.toObject();
        if (obj.value(QStringLiteral("type")).toString() == QLatin1String("text"))
            text += obj.value(QStringLiteral("text")).toString();
    }
    return text;
}

const QString kThinkOpen = QStringLiteral("<think");
const QString kThinkClose = QStringLiteral("</think");

/// Text of a non-streaming chat-completion response, or empty when the body is
/// not that shape.
QString jsonToText(const QByteArray& body) {
    const QJsonDocument doc = QJsonDocument::fromJson(body);
    if (!doc.isObject()) return QString();
    const QJsonArray choices = doc.object().value(QStringLiteral("choices")).toArray();
    if (choices.isEmpty()) return QString();
    return contentToString(choices.first().toObject()
                               .value(QStringLiteral("message"))
                               .toObject()
                               .value(QStringLiteral("content")));
}

/// Text of a server-sent-events stream, accumulated without emitting signals.
QString sseToText(const QByteArray& body) {
    QString text;
    for (const QByteArray& rawLine : body.split('\n')) {
        QByteArray line = rawLine.trimmed();
        if (!line.startsWith("data:")) continue;
        line = line.mid(5).trimmed();
        if (line.isEmpty() || line == "[DONE]") continue;
        const QJsonDocument doc = QJsonDocument::fromJson(line);
        if (!doc.isObject()) continue;
        const QJsonArray choices = doc.object().value(QStringLiteral("choices")).toArray();
        if (choices.isEmpty()) continue;
        const QJsonObject delta = choices.first().toObject()
                                      .value(QStringLiteral("delta")).toObject();
        text += contentToString(delta.value(QStringLiteral("content")));
    }
    return text;
}

/// Short, human-readable description of a body we could not parse. Showing the
/// first characters is what tells an HTML gateway page apart from a provider
/// that simply ignored the `stream` flag.
QString describeBody(const QByteArray& body) {
    const QString text = QString::fromUtf8(body).trimmed();
    if (text.isEmpty()) return QStringLiteral("空响应");
    if (text.startsWith(QLatin1Char('<'))
        || text.contains(QStringLiteral("<!doctype"), Qt::CaseInsensitive)) {
        return QStringLiteral("HTML 页面（多半是网关或代理的错误页）：") + text.left(100);
    }
    return text.left(160);
}

/// Longest suffix of @p text that is a prefix of @p needle. A tag split across
/// two SSE deltas must not be printed as literal text.
int danglingTagPrefix(const QString& text, const QString& needle) {
    const int maxLength = qMin(needle.size() - 1, text.size());
    for (int length = maxLength; length > 0; --length) {
        if (text.right(length).compare(needle.left(length), Qt::CaseInsensitive) == 0)
            return length;
    }
    return 0;
}

}  // namespace

AiClient::AiClient(QObject* parent)
    : QObject(parent), m_nam(new QNetworkAccessManager(this)) {
    m_retryTimer = new QTimer(this);
    m_retryTimer->setSingleShot(true);
    connect(m_retryTimer, &QTimer::timeout, this, &AiClient::startAttempt);

    // A provider may send finish_reason and then a usage block before closing;
    // give it a moment, then finish on our own.
    m_streamFiniTimer = new QTimer(this);
    m_streamFiniTimer->setSingleShot(true);
    m_streamFiniTimer->setInterval(1500);
    connect(m_streamFiniTimer, &QTimer::timeout, this, &AiClient::completeStream);

    // Last resort: a stream that goes silent and never closes.
    m_idleTimer = new QTimer(this);
    m_idleTimer->setSingleShot(true);
    m_idleTimer->setInterval(90000);
    connect(m_idleTimer, &QTimer::timeout, this, [this]() {
        if (m_finished) return;
        if (!m_text.trimmed().isEmpty()) {
            completeStream();
        } else {
            finishFailure(tr("AI 长时间没有返回内容。"));
        }
    });
}

AiClient::~AiClient() {
    abort();
}

QString AiClient::normalizedUrl(const QString& baseUrl) const {
    QString url = baseUrl.trimmed();
    while (url.endsWith(QLatin1Char('/'))) url.chop(1);
    if (url.endsWith(QLatin1String("/chat/completions"))) return url;
    if (url.endsWith(QLatin1String("/v1"))) return url + QLatin1String("/chat/completions");
    return url + QLatin1String("/v1/chat/completions");
}

QString AiClient::stripThinking(const QString& chunk, bool flush) {
    m_thinkPending += chunk;

    QString out;
    int i = 0;

    while (i < m_thinkPending.size()) {
        if (m_inThinking) {
            const int close = m_thinkPending.indexOf(kThinkClose, i, Qt::CaseInsensitive);
            if (close < 0) {
                // Keep only a tail that may be the start of the closing tag.
                const int keep = flush ? 0 : danglingTagPrefix(m_thinkPending.mid(i), kThinkClose);
                i = m_thinkPending.size() - keep;
                break;
            }
            const int tagEnd = m_thinkPending.indexOf(QLatin1Char('>'), close);
            if (tagEnd < 0) {
                // "</think" without its '>' yet: wait for the next delta.
                i = flush ? m_thinkPending.size() : close;
                break;
            }
            i = tagEnd + 1;
            m_inThinking = false;
        } else {
            const int open = m_thinkPending.indexOf(kThinkOpen, i, Qt::CaseInsensitive);
            if (open < 0) {
                const int keep = flush ? 0 : danglingTagPrefix(m_thinkPending.mid(i), kThinkOpen);
                out += m_thinkPending.mid(i, m_thinkPending.size() - i - keep);
                i = m_thinkPending.size() - keep;
                break;
            }
            out += m_thinkPending.mid(i, open - i);
            const int tagEnd = m_thinkPending.indexOf(QLatin1Char('>'), open);
            if (tagEnd < 0) {
                // "<think" without its '>' yet: wait for the next delta.
                i = flush ? m_thinkPending.size() : open;
                break;
            }
            i = tagEnd + 1;
            m_inThinking = true;
        }
    }

    m_thinkPending = m_thinkPending.mid(i);
    if (flush) m_thinkPending.clear();
    return out;
}

void AiClient::send(const AiConversation& conversation) {
    abort();
    const AiSettings& settings = aiSettings();
    if (!settings.isConfigured()) {
        emit failed(tr("AI 尚未配置：请在设置 → AI 里填写接口地址、模型和 API Key。"));
        return;
    }

    // Kept for retries: startAttempt() rebuilds the request from it.
    m_conversation = conversation;
    m_attempt = 0;
    m_retryPending = false;
    startAttempt();
}

void AiClient::startAttempt() {
    m_retryPending = false;

    const AiSettings& settings = aiSettings();

    QNetworkRequest request{QUrl(normalizedUrl(settings.baseUrl))};
    request.setHeader(QNetworkRequest::ContentTypeHeader,
                      QStringLiteral("application/json"));
    request.setRawHeader("Authorization",
                         QByteArray("Bearer ") + settings.apiKey.toUtf8());
    request.setRawHeader("Accept", settings.stream ? "text/event-stream"
                                                   : "application/json");
    request.setTransferTimeout(settings.timeoutMs);

    m_text.clear();
    m_buffer.clear();
    m_thinkPending.clear();
    m_finishReason.clear();
    m_inThinking = false;
    m_streaming = settings.stream;
    m_finished = false;
    ++m_attempt;

    if (m_streamFiniTimer) m_streamFiniTimer->stop();
    // The watchdog only applies to streaming: a non-streaming request has a
    // transfer timeout of its own and a slow reasoning model may legitimately
    // take longer than the idle window before its single response arrives.
    if (m_idleTimer) {
        if (m_streaming) m_idleTimer->start();
        else m_idleTimer->stop();
    }

    m_reply = m_nam->post(request, buildBody(m_conversation));
    connect(m_reply, &QNetworkReply::readyRead, this, &AiClient::onReadyRead);
    connect(m_reply, &QNetworkReply::finished, this, &AiClient::onReplyFinished);
}

void AiClient::abort() {
    if (m_retryTimer) m_retryTimer->stop();
    if (m_streamFiniTimer) m_streamFiniTimer->stop();
    if (m_idleTimer) m_idleTimer->stop();
    m_retryPending = false;

    if (!m_reply) {
        m_finished = true;
        return;
    }
    QNetworkReply* reply = m_reply;
    m_reply = nullptr;
    m_finished = true;
    reply->disconnect(this);
    reply->abort();
    reply->deleteLater();
}

void AiClient::completeStream() {
    if (m_finished) return;

    if (m_streamFiniTimer) m_streamFiniTimer->stop();
    if (m_idleTimer) m_idleTimer->stop();

    // Detach before aborting so a late finished() cannot re-parse the body.
    if (m_reply) {
        QNetworkReply* reply = m_reply;
        m_reply = nullptr;
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
    }

    if (m_text.trimmed().isEmpty()) {
        finishFailure(tr("AI 返回了空回答。"));
        return;
    }

    if (m_finishReason == QLatin1String("length")) {
        m_text += QStringLiteral("\n\n*（回答达到 max_tokens 上限，已被截断）*");
    }
    finishSuccess();
}

bool AiClient::retryableStatus(int httpStatus) {
    // 429: rate limited. 5xx: relay/upstream hiccup. Everything else is the
    // request's fault and retrying would fail the same way.
    return httpStatus == 429 || httpStatus == 500 || httpStatus == 502
        || httpStatus == 503 || httpStatus == 504;
}

bool AiClient::retryableNetworkError(int networkError) {
    switch (static_cast<QNetworkReply::NetworkError>(networkError)) {
    case QNetworkReply::TimeoutError:
    case QNetworkReply::ConnectionRefusedError:
    case QNetworkReply::RemoteHostClosedError:
    case QNetworkReply::HostNotFoundError:
    case QNetworkReply::TemporaryNetworkFailureError:
    case QNetworkReply::NetworkSessionFailedError:
    case QNetworkReply::ProxyConnectionClosedError:
    case QNetworkReply::ProxyTimeoutError:
    case QNetworkReply::InternalServerError:
    case QNetworkReply::ServiceUnavailableError:
    case QNetworkReply::UnknownNetworkError:
        return true;
    default:
        return false;
    }
}

QByteArray AiClient::buildBody(const AiConversation& conversation) const {
    const AiSettings& settings = aiSettings();

    QJsonArray messages;
    QJsonObject system;
    system.insert(QStringLiteral("role"), QStringLiteral("system"));
    system.insert(QStringLiteral("content"), settings.systemPrompt);
    messages.append(system);

    for (const AiMessage& message : conversation.messages) {
        // A failed/empty assistant placeholder must not reach the API.
        if (!message.isUser() && message.text.trimmed().isEmpty()) continue;

        QJsonObject obj;
        obj.insert(QStringLiteral("role"),
                   message.isUser() ? QStringLiteral("user")
                                    : QStringLiteral("assistant"));
        if (message.isUser() && !message.images.isEmpty()) {
            QJsonArray content;

            QJsonObject textPart;
            textPart.insert(QStringLiteral("type"), QStringLiteral("text"));
            textPart.insert(QStringLiteral("text"),
                            message.text.trimmed().isEmpty()
                                ? settings.defaultShotPrompt
                                : message.text);
            content.append(textPart);

            for (const QString& name : message.images) {
                const QByteArray base64 = imageAsBase64Png(
                    AiStore::instance().imagePath(conversation.id, name));
                if (base64.isEmpty()) continue;

                QJsonObject url;
                url.insert(QStringLiteral("url"),
                           QStringLiteral("data:image/png;base64,")
                               + QString::fromLatin1(base64));
                QJsonObject imagePart;
                imagePart.insert(QStringLiteral("type"), QStringLiteral("image_url"));
                imagePart.insert(QStringLiteral("image_url"), url);
                content.append(imagePart);
            }
            obj.insert(QStringLiteral("content"), content);
        } else {
            obj.insert(QStringLiteral("content"), message.text);
        }
        messages.append(obj);
    }

    QJsonObject body;
    body.insert(QStringLiteral("model"), settings.model);
    body.insert(QStringLiteral("messages"), messages);
    body.insert(QStringLiteral("stream"), settings.stream);
    body.insert(QStringLiteral("max_tokens"), settings.maxTokens);
    body.insert(QStringLiteral("temperature"), settings.temperature);
    return QJsonDocument(body).toJson(QJsonDocument::Compact);
}

void AiClient::onReadyRead() {
    if (!m_reply) return;
    m_buffer += m_reply->readAll();

    int newline = -1;
    while ((newline = m_buffer.indexOf('\n')) >= 0) {
        const QByteArray line = m_buffer.left(newline);
        m_buffer.remove(0, newline + 1);
        handleSseLine(line);
    }
}

void AiClient::handleSseLine(const QByteArray& rawLine) {
    if (m_finished) return;

    QByteArray line = rawLine.trimmed();
    if (line.isEmpty() || line.startsWith(':')) return;  // comment / keep-alive
    if (!line.startsWith("data:")) return;
    line = line.mid(5).trimmed();
    if (line.isEmpty()) return;

    if (line == "[DONE]") {
        // Do not wait for the connection to close: plenty of gateways keep an
        // SSE socket open after the terminator, and waiting left the panel on
        // "正在回答" until the transfer timeout.
        completeStream();
        return;
    }

    const QJsonDocument doc = QJsonDocument::fromJson(line);
    if (!doc.isObject()) return;

    const QJsonArray choices = doc.object().value(QStringLiteral("choices")).toArray();
    if (choices.isEmpty()) return;
    const QJsonObject choice = choices.first().toObject();

    // "length" means the answer was cut at max_tokens; "stop" is normal. The
    // stream may also end here without a [DONE] and without closing.
    const QJsonValue finish = choice.value(QStringLiteral("finish_reason"));
    if (finish.isString() && !finish.toString().isEmpty()) {
        m_finishReason = finish.toString();
        if (m_streamFiniTimer) m_streamFiniTimer->start();
    }

    const QJsonObject delta = choice.value(QStringLiteral("delta")).toObject();
    const QString raw = contentToString(delta.value(QStringLiteral("content")));
    if (raw.isEmpty()) return;

    // Reasoning models may stream the chain of thought inside `content` with
    // <think> tags; strip it so only the answer reaches the transcript.
    const QString content = stripThinking(raw);
    if (content.isEmpty()) return;

    m_text += content;
    if (m_idleTimer) m_idleTimer->start();
    emit chunkReceived(content);
}

void AiClient::onReplyFinished() {
    if (!m_reply || m_finished) return;

    QNetworkReply* reply = m_reply;
    m_reply = nullptr;

    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const int networkError = static_cast<int>(reply->error());
    const QString errorText = reply->errorString();
    const QByteArray retryAfter = reply->rawHeader("Retry-After");

    // Everything not consumed yet. For a streaming request the previous deltas
    // are already in m_text; the raw body is what the diagnostics below use.
    QByteArray body = reply->readAll();
    if (m_streaming) {
        body = m_buffer + body;
        m_buffer.clear();
    }
    reply->deleteLater();

    if (networkError != QNetworkReply::NoError) {
        const QString detail = QString::fromUtf8(body).trimmed().left(400);

        // Retry only when nothing has been streamed yet: restarting after a
        // partial answer would append a second copy of the text.
        const bool canRetry = m_text.isEmpty() && m_attempt < m_maxAttempts
            && (retryableNetworkError(networkError) || retryableStatus(status));

        if (canRetry) {
            // Backoff: 1s, 2s, 4s ... A 429 additionally honours Retry-After.
            int delayMs = 1000 * (1 << qBound(0, m_attempt - 1, 4));
            if (status == 429) {
                bool ok = false;
                const int seconds = QString::fromLatin1(retryAfter).toInt(&ok);
                if (ok && seconds > 0) delayMs = qMax(delayMs, seconds * 1000);
                delayMs = qMax(delayMs, 2000);
            }
            delayMs = qBound(500, delayMs, 30000);

            m_retryPending = true;
            const QString reason = status > 0
                ? QStringLiteral("HTTP %1").arg(status)
                : errorText;
            emit retrying(m_attempt, m_maxAttempts, reason);
            m_retryTimer->start(delayMs);
            return;
        }

        QString message = tr("AI 请求失败");
        if (status > 0) message += QStringLiteral("（HTTP %1）").arg(status);
        if (!detail.isEmpty()) message += QStringLiteral("：") + detail;
        finishFailure(message);
        return;
    }

    if (m_streaming) {
        if (!body.trimmed().isEmpty()) {
            for (const QByteArray& line : body.split('\n')) handleSseLine(line);
        }
        // A [DONE] in the drained tail completes the turn on its own.
        if (m_finished) return;
        // Some relays ignore "stream": true and answer with a single JSON body.
        if (m_text.trimmed().isEmpty()) m_text = jsonToText(body);
    } else {
        m_text = jsonToText(body);
        // ... and some stream even when stream is false.
        if (m_text.trimmed().isEmpty()) m_text = sseToText(body);
    }

    // Same reasoning-stripping as the streaming path.
    m_thinkPending.clear();
    m_inThinking = false;
    m_text = stripThinking(m_text, /*flush=*/true);

    if (m_text.trimmed().isEmpty()) {
        finishFailure(tr("AI 返回了无法解析的内容：%1").arg(describeBody(body)));
        return;
    }
    finishSuccess();
}

void AiClient::finishSuccess() {
    if (m_finished) return;
    m_finished = true;
    emit finished(m_text);
}

void AiClient::finishFailure(const QString& message) {
    if (m_finished) return;
    m_finished = true;
    emit failed(message);
}
