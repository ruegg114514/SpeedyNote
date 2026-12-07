#pragma once

// ============================================================================
// AiStore - persisted AI conversations, one file per conversation
// ============================================================================
// Layout under QStandardPaths::AppDataLocation/ai:
//
//   sessions/index.json              lightweight list for the sidebar
//   sessions/<uuid>.json             one conversation incl. messages
//   sessions/<uuid>/images/<file>    screenshot / paste attachments
//
// Conversations are keyed by document (AiConversation::docKey), not stored
// inside the notebook bundle: a user with several notebooks should still see
// the chat that belongs to the PDF they are reading, and deleting a notebook
// must not silently delete its history (the user can delete a conversation
// explicitly from the list).
// ============================================================================

#include <QImage>
#include <QString>
#include <QVector>

#include "AiTypes.h"

class AiStore {
public:
    static AiStore& instance();

    /// Directory that holds everything (created on demand).
    QString rootDir() const;

    /// Metadata-only view used to build the conversation list.
    QVector<AiConversation> loadIndex();

    /// Full conversation (messages included). Invalid id -> empty struct.
    AiConversation load(const QString& id);

    /// Persist the conversation and refresh its index row.
    bool save(const AiConversation& conversation);

    /// Delete the conversation file, its images and its index row.
    bool remove(const QString& id);

    /// Store a PNG copy of @p image for that conversation; returns the file
    /// name to keep in AiMessage::images (empty on failure).
    QString saveImage(const QString& conversationId, const QImage& image);

    /// Absolute path of an attachment.
    QString imagePath(const QString& conversationId, const QString& fileName) const;

    /// Where "存为笔记" writes when the notebook has not been saved yet.
    QString fallbackNotesDir() const;

private:
    AiStore() = default;

    QString sessionsDir() const;
    QString conversationFile(const QString& id) const;
    QString imagesDir(const QString& conversationId) const;
};
