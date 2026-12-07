#include "AiStore.h"

#include <QDateTime>

#include <algorithm>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUuid>

namespace {

constexpr int kMaxImageEdge = 1568;  // Keeps vision requests small enough.

QString firstLineOf(const QString& text) {
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (const QString& line : lines) {
        const QString trimmed = line.trimmed();
        if (!trimmed.isEmpty()) return trimmed;
    }
    return QString();
}

QJsonObject messageToJson(const AiMessage& message) {
    QJsonObject obj;
    obj.insert(QStringLiteral("role"),
               message.role == AiMessage::Role::User ? QStringLiteral("user")
                                                     : QStringLiteral("assistant"));
    obj.insert(QStringLiteral("text"), message.text);
    if (message.time > 0) obj.insert(QStringLiteral("time"), message.time);
    if (message.failed) obj.insert(QStringLiteral("failed"), true);
    if (!message.images.isEmpty()) {
        QJsonArray images;
        for (const QString& name : message.images) images.append(name);
        obj.insert(QStringLiteral("images"), images);
    }
    return obj;
}

AiMessage messageFromJson(const QJsonObject& obj) {
    AiMessage message;
    message.role = obj.value(QStringLiteral("role")).toString() == QLatin1String("assistant")
        ? AiMessage::Role::Assistant : AiMessage::Role::User;
    message.text = obj.value(QStringLiteral("text")).toString();
    message.time = qint64(obj.value(QStringLiteral("time")).toDouble());
    message.failed = obj.value(QStringLiteral("failed")).toBool();
    const QJsonArray images = obj.value(QStringLiteral("images")).toArray();
    for (const QJsonValue& value : images) {
        const QString name = value.toString();
        if (!name.isEmpty()) message.images.append(name);
    }
    return message;
}

QJsonObject summaryToJson(const AiConversation& conversation) {
    QJsonObject obj;
    obj.insert(QStringLiteral("id"), conversation.id);
    obj.insert(QStringLiteral("docKey"), conversation.docKey);
    obj.insert(QStringLiteral("docName"), conversation.docName);
    obj.insert(QStringLiteral("title"), conversation.title);
    obj.insert(QStringLiteral("created"), double(conversation.created));
    obj.insert(QStringLiteral("updated"), double(conversation.updated));
    return obj;
}

AiConversation summaryFromJson(const QJsonObject& obj) {
    AiConversation conversation;
    conversation.id = obj.value(QStringLiteral("id")).toString();
    conversation.docKey = obj.value(QStringLiteral("docKey")).toString();
    conversation.docName = obj.value(QStringLiteral("docName")).toString();
    conversation.title = obj.value(QStringLiteral("title")).toString();
    conversation.created = qint64(obj.value(QStringLiteral("created")).toDouble());
    conversation.updated = qint64(obj.value(QStringLiteral("updated")).toDouble());
    return conversation;
}

}  // namespace

AiStore& AiStore::instance() {
    static AiStore store;
    return store;
}

QString AiStore::rootDir() const {
    const QString base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return base + QStringLiteral("/ai");
}

QString AiStore::sessionsDir() const {
    return rootDir() + QStringLiteral("/sessions");
}

QString AiStore::conversationFile(const QString& id) const {
    return sessionsDir() + QLatin1Char('/') + id + QStringLiteral(".json");
}

QString AiStore::imagesDir(const QString& conversationId) const {
    return sessionsDir() + QLatin1Char('/') + conversationId + QStringLiteral("/images");
}

QString AiStore::fallbackNotesDir() const {
    return rootDir() + QStringLiteral("/notes");
}

QVector<AiConversation> AiStore::loadIndex() {
    QVector<AiConversation> conversations;

    QFile indexFile(sessionsDir() + QStringLiteral("/index.json"));
    if (indexFile.open(QIODevice::ReadOnly)) {
        const QJsonDocument doc = QJsonDocument::fromJson(indexFile.readAll());
        indexFile.close();
        if (doc.isArray()) {
            for (const QJsonValue& value : doc.array()) {
                AiConversation conversation = summaryFromJson(value.toObject());
                if (conversation.isValid()) conversations.append(conversation);
            }
        }
    }

    if (conversations.isEmpty()) {
        // No (valid) index: rebuild it from the per-conversation files so a
        // damaged index never hides the user's history.
        QDir dir(sessionsDir());
        dir.mkpath(QStringLiteral("."));
        const QStringList files = dir.entryList({QStringLiteral("*.json")}, QDir::Files);
        for (const QString& name : files) {
            if (name == QLatin1String("index.json")) continue;
            QFile file(dir.filePath(name));
            if (!file.open(QIODevice::ReadOnly)) continue;
            const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
            file.close();
            if (!doc.isObject()) continue;
            const QJsonObject obj = doc.object();
            AiConversation conversation = summaryFromJson(obj);
            if (!conversation.isValid()) continue;
            const QJsonArray messages = obj.value(QStringLiteral("messages")).toArray();
            conversation.messages.reserve(messages.size());
            conversations.append(conversation);
        }
    }

    std::sort(conversations.begin(), conversations.end(),
              [](const AiConversation& a, const AiConversation& b) {
                  return a.updated > b.updated;
              });
    return conversations;
}

AiConversation AiStore::load(const QString& id) {
    QFile file(conversationFile(id));
    if (!file.open(QIODevice::ReadOnly)) return {};
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    file.close();
    if (!doc.isObject()) return {};

    const QJsonObject obj = doc.object();
    AiConversation conversation = summaryFromJson(obj);
    if (!conversation.isValid()) return {};

    const QJsonArray messages = obj.value(QStringLiteral("messages")).toArray();
    conversation.messages.reserve(messages.size());
    for (const QJsonValue& value : messages) {
        conversation.messages.append(messageFromJson(value.toObject()));
    }
    return conversation;
}

bool AiStore::save(const AiConversation& conversation) {
    if (!conversation.isValid()) return false;

    QDir dir;
    if (!dir.mkpath(sessionsDir())) return false;

    QJsonObject obj = summaryToJson(conversation);
    QJsonArray messages;
    for (const AiMessage& message : conversation.messages) {
        messages.append(messageToJson(message));
    }
    obj.insert(QStringLiteral("messages"), messages);

    QSaveFile file(conversationFile(conversation.id));
    if (!file.open(QIODevice::WriteOnly)) return false;
    file.write(QJsonDocument(obj).toJson(QJsonDocument::Indented));
    if (!file.commit()) return false;

    // Refresh the index row (cheap: the list is small and bounded by the
    // number of conversations the user actually created).
    QVector<AiConversation> index = loadIndex();
    bool replaced = false;
    for (AiConversation& entry : index) {
        if (entry.id != conversation.id) continue;
        entry = summaryFromJson(summaryToJson(conversation));
        replaced = true;
        break;
    }
    if (!replaced) index.prepend(summaryFromJson(summaryToJson(conversation)));
    std::sort(index.begin(), index.end(),
              [](const AiConversation& a, const AiConversation& b) {
                  return a.updated > b.updated;
              });

    QJsonArray array;
    for (const AiConversation& entry : index) array.append(summaryToJson(entry));
    QSaveFile indexFile(sessionsDir() + QStringLiteral("/index.json"));
    if (!indexFile.open(QIODevice::WriteOnly)) return true;  // conversation is saved
    indexFile.write(QJsonDocument(array).toJson(QJsonDocument::Indented));
    indexFile.commit();
    return true;
}

bool AiStore::remove(const QString& id) {
    if (id.isEmpty()) return false;

    QFile::remove(conversationFile(id));
    QDir(imagesDir(id)).removeRecursively();
    // Remove the now-empty per-conversation directory.
    QDir(sessionsDir()).rmdir(id);

    QVector<AiConversation> index = loadIndex();
    QJsonArray array;
    for (const AiConversation& entry : index) {
        if (entry.id == id) continue;
        array.append(summaryToJson(entry));
    }
    QSaveFile indexFile(sessionsDir() + QStringLiteral("/index.json"));
    if (indexFile.open(QIODevice::WriteOnly)) {
        indexFile.write(QJsonDocument(array).toJson(QJsonDocument::Indented));
        indexFile.commit();
    }
    return true;
}

QString AiStore::saveImage(const QString& conversationId, const QImage& image) {
    if (conversationId.isEmpty() || image.isNull()) return QString();

    QDir dir;
    if (!dir.mkpath(imagesDir(conversationId))) return QString();

    QImage scaled = image;
    if (qMax(scaled.width(), scaled.height()) > kMaxImageEdge) {
        scaled = scaled.scaled(kMaxImageEdge, kMaxImageEdge,
                               Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }

    const QString name = QStringLiteral("img-%1-%2.png")
                             .arg(QDateTime::currentMSecsSinceEpoch())
                             .arg(QUuid::createUuid().toString(QUuid::WithoutBraces).left(8));
    const QString path = imagesDir(conversationId) + QLatin1Char('/') + name;
    if (!scaled.save(path, "PNG")) return QString();
    return name;
}

QString AiStore::imagePath(const QString& conversationId, const QString& fileName) const {
    if (conversationId.isEmpty() || fileName.isEmpty()) return QString();
    return imagesDir(conversationId) + QLatin1Char('/') + fileName;
}
