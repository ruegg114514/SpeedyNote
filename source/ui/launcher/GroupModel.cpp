#include "GroupModel.h"

#include <QFileInfo>
#include <QMap>
#include <QStringList>

GroupModel::GroupModel(QObject* parent)
    : QAbstractListModel(parent)
{
    // Connect to library changes
    connect(NotebookLibrary::instance(), &NotebookLibrary::libraryChanged,
            this, [this]() { reload(); });
    
    // Initial load
    forceReload();
}

int GroupModel::rowCount(const QModelIndex& parent) const
{
    if (parent.isValid()) {
        return 0;  // Flat list, no children
    }
    return static_cast<int>(m_displayList.size());
}

QVariant GroupModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_displayList.size()) {
        return QVariant();
    }
    
    const DisplayItem& item = m_displayList.at(index.row());
    
    switch (role) {
        case Qt::DisplayRole:
            if (item.type == GroupHeaderItem) {
                return item.groupName;
            } else {
                return item.notebook.displayName();
            }
    
        case Qt::ToolTipRole:
            if (item.type == NotebookCardItem) {
                return QFileInfo(item.notebook.bundlePath).fileName();
            }
            return QVariant();
            
        case ItemTypeRole:
            return static_cast<int>(item.type);
            
        // === NotebookCardDelegate roles ===
        case NotebookInfoRole:
            if (item.type == NotebookCardItem) {
                return QVariant::fromValue(item.notebook);
            }
            return QVariant();
            
        case BundlePathRole:
            if (item.type == NotebookCardItem) {
                return item.notebook.bundlePath;
            }
            return QString();
            
        case DisplayNameRole:
            if (item.type == NotebookCardItem) {
                return item.notebook.displayName();
            }
            return QString();
            
        case ThumbnailPathRole:
            if (item.type == NotebookCardItem) {
                return NotebookLibrary::instance()->thumbnailPathFor(item.notebook.bundlePath);
            }
            return QString();
            
        case IsStarredRole:
            if (item.type == NotebookCardItem) {
                return item.notebook.isStarred;
            }
            return false;
            
        case IsPdfBasedRole:
            if (item.type == NotebookCardItem) {
                return item.notebook.isPdfBased;
            }
            return false;
            
        case IsEdgelessRole:
            if (item.type == NotebookCardItem) {
                return item.notebook.isEdgeless;
            }
            return false;
            
        case LastModifiedRole:
            if (item.type == NotebookCardItem) {
                return item.notebook.lastModified;
            }
            return QDateTime();
            
        // === GroupHeaderDelegate roles ===
        case GroupIdRole:
            if (item.type == GroupHeaderItem) {
                return item.groupId;
            }
            return QString();
            
        case GroupNameRole:
            if (item.type == GroupHeaderItem) {
                return item.groupName;
            }
            return QString();
            
        case IsCollapsedRole:
            if (item.type == GroupHeaderItem) {
                return m_collapsedGroups.value(item.groupId, false);
            }
            return false;
            
        case GroupMemberCountRole:
            if (item.type == GroupHeaderItem) {
                return item.memberCount;
            }
            return 0;
            
        case IsUngroupedRole:
            return item.type == GroupHeaderItem && item.isUngrouped;
            
        default:
            return QVariant();
    }
}

QHash<int, QByteArray> GroupModel::roleNames() const
{
    QHash<int, QByteArray> roles = QAbstractListModel::roleNames();
    
    // Item type
    roles[ItemTypeRole] = "itemType";
    
    // NotebookCardDelegate roles
    roles[NotebookInfoRole] = "notebookInfo";
    roles[BundlePathRole] = "bundlePath";
    roles[DisplayNameRole] = "displayName";
    roles[ThumbnailPathRole] = "thumbnailPath";
    roles[IsStarredRole] = "isStarred";
    roles[IsPdfBasedRole] = "isPdfBased";
    roles[IsEdgelessRole] = "isEdgeless";
    roles[LastModifiedRole] = "lastModified";
    
    // GroupHeaderDelegate roles
    roles[GroupIdRole] = "groupId";
    roles[GroupNameRole] = "groupName";
    roles[IsCollapsedRole] = "isCollapsed";
    roles[GroupMemberCountRole] = "groupMemberCount";
    roles[IsUngroupedRole] = "isUngrouped";
    
    return roles;
}

bool GroupModel::reload()
{
    // Check if content actually changed (smart reload)
    QString newSignature = computeContentSignature();
    if (newSignature == m_contentSignature) {
        return false;  // No change, skip rebuild
    }
    
    m_contentSignature = newSignature;
    
    beginResetModel();
    buildDisplayList();
    endResetModel();
    
    emit dataReloaded();
    return true;
}

void GroupModel::forceReload()
{
    m_contentSignature = computeContentSignature();
    
    beginResetModel();
    buildDisplayList();
    endResetModel();
    
    emit dataReloaded();
}

void GroupModel::toggleGroup(const QString& groupId)
{
    bool currentState = m_collapsedGroups.value(groupId, false);
    setGroupCollapsed(groupId, !currentState);
}

bool GroupModel::isGroupCollapsed(const QString& groupId) const
{
    return m_collapsedGroups.value(groupId, false);
}

void GroupModel::setGroupCollapsed(const QString& groupId, bool collapsed)
{
    if (m_collapsedGroups.value(groupId, false) == collapsed) {
        return;  // No change
    }
    
    m_collapsedGroups[groupId] = collapsed;
    
    // Rebuild display list to add/remove notebook items
    beginResetModel();
    buildDisplayList();
    endResetModel();
    
    emit groupToggled(groupId, collapsed);
}

GroupModel::ItemType GroupModel::itemTypeAt(const QModelIndex& index) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_displayList.size()) {
        return GroupHeaderItem;  // Default, but shouldn't be used for invalid indices
    }
    return m_displayList.at(index.row()).type;
}

QString GroupModel::groupIdAt(const QModelIndex& index) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_displayList.size()) {
        return QString();
    }
    const DisplayItem& item = m_displayList.at(index.row());
    if (item.type == GroupHeaderItem) {
        return item.groupId;
    }
    return QString();
}

int GroupModel::rowForGroup(const QString& groupId) const
{
    for (int i = 0; i < m_displayList.size(); ++i) {
        const DisplayItem& item = m_displayList.at(i);
        if (item.type == GroupHeaderItem && item.groupId == groupId) {
            return i;
        }
    }
    return -1;  // Not found
}

QString GroupModel::bundlePathAt(const QModelIndex& index) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_displayList.size()) {
        return QString();
    }
    const DisplayItem& item = m_displayList.at(index.row());
    if (item.type == NotebookCardItem) {
        return item.notebook.bundlePath;
    }
    return QString();
}

NotebookInfo GroupModel::notebookAt(const QModelIndex& index) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_displayList.size()) {
        return NotebookInfo();
    }
    const DisplayItem& item = m_displayList.at(index.row());
    if (item.type == NotebookCardItem) {
        return item.notebook;
    }
    return NotebookInfo();
}

QString GroupModel::ungroupedName()
{
    return tr("Ungrouped");
}

void GroupModel::buildDisplayList()
{
    m_displayList.clear();
    
    NotebookLibrary* lib = NotebookLibrary::instance();
    const QList<NotebookGroup> groups = lib->groups();
    
    // Index the library's notebooks by path so group members can be resolved
    // to full NotebookInfo records (name, thumbnail, type, dates).
    QMap<QString, NotebookInfo> byPath;
    for (const NotebookInfo& info : lib->recentNotebooks()) {
        byPath.insert(info.bundlePath, info);
    }
    
    // === The built-in "Ungrouped" section ===
    //
    // It always comes first and holds exactly the notebooks that do not
    // belong to any real group. It is computed, never stored, so it stays
    // correct as groups are created, renamed and deleted.
    const QList<NotebookInfo> ungrouped = lib->ungroupedNotebooks();
    
    if (!ungrouped.isEmpty()) {
        DisplayItem header;
        header.type = GroupHeaderItem;
        header.groupId = NotebookLibrary::UNGROUPED_GROUP_ID;
        header.groupName = ungroupedName();
        header.memberCount = static_cast<int>(ungrouped.size());
        header.isUngrouped = true;
        m_displayList.append(header);
        
        if (!m_collapsedGroups.value(header.groupId, false)) {
            for (const NotebookInfo& info : ungrouped) {
                DisplayItem item;
                item.type = NotebookCardItem;
                item.groupId = header.groupId;
                item.notebook = info;
                m_displayList.append(item);
            }
        }
    }
    
    // === The user-created groups ===
    for (const NotebookGroup& group : groups) {
        // Add group header
        DisplayItem header;
        header.type = GroupHeaderItem;
        header.groupId = group.id;
        header.groupName = group.name;
        header.memberCount = static_cast<int>(group.bundlePaths.size());
        m_displayList.append(header);
        
        // Add notebooks only if the group is NOT collapsed
        if (m_collapsedGroups.value(group.id, false)) {
            continue;
        }
        
        for (const QString& path : group.bundlePaths) {
            // Skip members the library no longer tracks (deleted notebooks).
            const auto it = byPath.constFind(path);
            if (it == byPath.constEnd()) {
                continue;
            }
            
            DisplayItem item;
            item.type = NotebookCardItem;
            item.groupId = group.id;
            item.notebook = it.value();
            m_displayList.append(item);
        }
    }
}

QString GroupModel::computeContentSignature() const
{
    // Capture structural content only: which groups exist, their names, their
    // order, and their members. Metadata (lastAccessed, lastModified) is
    // deliberately excluded so opening a notebook does not force a rebuild.
    
    NotebookLibrary* lib = NotebookLibrary::instance();
    const QList<NotebookGroup> groups = lib->groups();
    
    QStringList parts;
    parts.reserve(groups.size() + 1);
    
    // The Ungrouped section changes whenever a notebook joins or leaves a
    // group, so its membership has to be part of the signature.
    QStringList ungroupedPaths;
    for (const NotebookInfo& info : lib->ungroupedNotebooks()) {
        ungroupedPaths << info.bundlePath;
    }
    ungroupedPaths.sort();
    parts << NotebookLibrary::UNGROUPED_GROUP_ID + "|" + ungroupedPaths.join(",");
    
    for (const NotebookGroup& group : groups) {
        QStringList paths = group.bundlePaths;
        paths.sort();  // Consistent ordering
        parts << group.id + "|" + group.name + "|" + paths.join(",");
    }
    
    return parts.join(";");
}
