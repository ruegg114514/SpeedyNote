#pragma once

// ============================================================================
// AiTypes - data model shared by the AI chat panel, store and client
// ============================================================================
// A conversation belongs to one document (docKey). Several conversations may
// belong to the same document: the sidebar lists them grouped by document, so
// "one PDF, one chat" is not a restriction, it is just the default the panel
// creates when it finds no conversation for the active document.
//
// Images are stored as files next to the conversation (see AiStore) and the
// message only keeps the file name, so a chat with many screenshots does not
// balloon the JSON index.
// ============================================================================

#include <QString>
#include <QStringList>
#include <QVector>

struct AiMessage {
    enum class Role { User, Assistant };

    Role      role = Role::User;
    QString   text;
    QStringList images;   ///< File names inside the conversation's images dir.
    qint64    time = 0;   ///< Epoch milliseconds (clock() formatting is UI side).
    bool      failed = false;

    bool isUser() const { return role == Role::User; }
};

struct AiConversation {
    QString     id;        ///< UUID, also the storage file name.
    QString     docKey;    ///< Document identity (bundle path or session id).
    QString     docName;   ///< Display name ("正在编辑的 PDF" fallback).
    QString     title;     ///< Auto-derived from the first question, then editable.
    qint64      created = 0;
    qint64      updated = 0;
    QVector<AiMessage> messages;

    bool isValid() const { return !id.isEmpty(); }
};
