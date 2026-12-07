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

}  // namespace

AiClient::AiClient(QObject* parent)
    : QObject(parent), m_nam(new QNetworkAccessManager(this)) {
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

void AiClient::send(const AiConversation& conversation) {
    abort();
    const AiSettings& settings = aiSettings();
    if (!settings.isConfigured()) {
        emit failed(tr("AI 尚未配置：请在设置 → AI 里填写接口地址、模型和 API Key。"));
        return;
    }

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
    m_streaming = settings.stream;
    m_finished = false;

    m_reply = m_nam->post(request, buildBody(conversation));
    connect(m_reply, &QNetworkReply::readyRead, this, &AiClient::onReadyRead);
    connect(m_reply, &QNetworkReply::finished, this, &AiClient::onReplyFinished);
}

void AiClient::abort() {
    if (!m_reply) return;
    QNetworkReply* reply = m_reply;
    m_reply = nullptr;
    m_finished = true;
    reply->disconnect(this);
    reply->abort();
    reply->deleteLater();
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
    QByteArray line = rawLine.trimmed();
    if (line.isEmpty() || line.startsWith(':')) return;  // comment / keep-alive
    if (!line.startsWith("data:")) return;
    line = line.mid(5).trimmed();
    if (line.isEmpty()) return;
    if (line == "[DONE]") return;  // completion is signalled by finished()

    const QJsonDocument doc = QJsonDocument::fromJson(line);
    if (!doc.isObject()) return;

    const QJsonArray choices = doc.object().value(QStringLiteral("choices")).toArray();
    if (choices.isEmpty()) return;
    const QJsonObject choice = choices.first().toObject();
    const QJsonObject delta = choice.value(QStringLiteral("delta")).toObject();
    const QString content = contentToString(delta.value(QStringLiteral("content")));
    if (content.isEmpty()) return;

    m_text += content;
    emit chunkReceived(content);
}

void AiClient::onReplyFinished() {
    if (!m_reply || m_finished) return;

    QNetworkReply* reply = m_reply;
    m_reply = nullptr;

    // Drain anything the SSE parser has not seen yet.
    if (m_streaming) {
        m_buffer += reply->readAll();
        if (!m_buffer.trimmed().isEmpty()) {
            for (const QByteArray& line : m_buffer.split('\n')) handleSseLine(line);
            m_buffer.clear();
        }
    }

    if (reply->error() != QNetworkReply::NoError) {
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray errorBody = reply->readAll();
        const QString detail = QString::fromUtf8(errorBody).trimmed().left(400);
        reply->deleteLater();
        QString message = tr("AI 请求失败");
        if (status > 0) message += QStringLiteral("（HTTP %1）").arg(status);
        if (!detail.isEmpty()) message += QStringLiteral("：") + detail;
        finishFailure(message);
        return;
    }

    if (!m_streaming) {
        const QJsonDocument doc = QJsonDocument::fromJson(reply->readAll());
        reply->deleteLater();
        if (!doc.isObject()) {
            finishFailure(tr("无法解析 AI 响应（不是 JSON）。"));
            return;
        }
        const QJsonArray choices = doc.object().value(QStringLiteral("choices")).toArray();
        if (choices.isEmpty()) {
            finishFailure(tr("AI 响应里没有 choices。"));
            return;
        }
        m_text = contentToString(choices.first().toObject()
                                     .value(QStringLiteral("message"))
                                     .toObject()
                                     .value(QStringLiteral("content")));
    } else {
        reply->deleteLater();
    }

    if (m_text.trimmed().isEmpty()) {
        finishFailure(tr("AI 返回了空回答。"));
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
