#ifndef GROUPMODEL_H
#define GROUPMODEL_H

#include <QAbstractListModel>
#include <QList>
#include <QMap>
#include <QSet>
#include "../../core/NotebookLibrary.h"

/**
 * @brief Data model for the Groups view.
 *
 * GroupModel presents the user's groups as a flat list model, suitable for
 * QListView rendering. The display list interleaves group headers with
 * notebook cards:
 *
 * @code
 * [GroupHeader: "Course Notes"]
 * [NotebookCard: notebook1]
 * [NotebookCard: notebook2]
 * [GroupHeader: "Exam Prep"]
 * [NotebookCard: notebook3]
 * @endcode
 *
 * When a group is collapsed, its notebook cards are NOT in the display list.
 * This provides true virtualization - collapsed groups cost nothing.
 *
 * Unlike StarredModel (which only shows starred notebooks inside starred
 * folders), GroupModel shows every notebook that belongs to a group,
 * regardless of whether it is starred.
 *
 * Works with NotebookCardDelegate and GroupHeaderDelegate; the view can use
 * ItemTypeRole to determine which delegate to use.
 */
class GroupModel : public QAbstractListModel {
    Q_OBJECT

public:
    /**
     * @brief Item type for distinguishing group headers from notebook cards.
     */
    enum ItemType {
        GroupHeaderItem = 0,
        NotebookCardItem = 1
    };
    Q_ENUM(ItemType)
    
    /**
     * @brief Data roles for this model.
     *
     * Roles are designed to be compatible with both NotebookCardDelegate
     * and GroupHeaderDelegate.
     */
    enum Roles {
        // Item type role (for both delegates)
        ItemTypeRole = Qt::UserRole + 1,
        
        // NotebookCardDelegate roles (Qt::UserRole + 100 range)
        NotebookInfoRole = Qt::UserRole + 100,
        BundlePathRole,
        DisplayNameRole,
        ThumbnailPathRole,
        IsStarredRole,
        IsPdfBasedRole,
        IsEdgelessRole,
        LastModifiedRole,
        
        // GroupHeaderDelegate roles (Qt::UserRole + 250 range)
        GroupIdRole = Qt::UserRole + 250,
        GroupNameRole,
        IsCollapsedRole,
        GroupMemberCountRole,
        IsUngroupedRole,        // bool: this is the built-in Ungrouped group
    };
    
    explicit GroupModel(QObject* parent = nullptr);
    
    // QAbstractListModel interface
    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;
    
    /**
     * @brief Reload data from NotebookLibrary.
     *
     * Only rebuilds if the content signature has changed (smart reload).
     * @return True if a rebuild occurred, false if data was unchanged.
     */
    bool reload();
    
    /**
     * @brief Force a full reload regardless of content signature.
     */
    void forceReload();
    
    /**
     * @brief Toggle collapsed state of a group.
     * @param groupId The group to toggle.
     */
    void toggleGroup(const QString& groupId);
    
    /**
     * @brief Check if a group is collapsed.
     * @param groupId The group to check.
     * @return True if collapsed, false if expanded.
     */
    bool isGroupCollapsed(const QString& groupId) const;
    
    /**
     * @brief Set collapsed state for a group.
     * @param groupId The group id.
     * @param collapsed True to collapse, false to expand.
     */
    void setGroupCollapsed(const QString& groupId, bool collapsed);
    
    /**
     * @brief Check if the model has any items.
     */
    bool isEmpty() const { return m_displayList.isEmpty(); }
    
    /**
     * @brief Get the item type at a specific index.
     * @param index The model index.
     * @return The item type.
     */
    ItemType itemTypeAt(const QModelIndex& index) const;
    
    /**
     * @brief Get the group id at a specific index (for group headers).
     * @param index The model index.
     * @return The group id, or empty string if not a group header.
     */
    QString groupIdAt(const QModelIndex& index) const;
    
    /**
     * @brief Get the display name of the built-in "Ungrouped" group.
     *
     * Lives here because the name is translated in the model's context.
     * NotebookLibrary uses it to keep a user-created group from taking a
     * name that would be indistinguishable from the Ungrouped section.
     *
     * @return The localized display name.
     */
    static QString ungroupedName();
    
    /**
     * @brief Find the row index of a group header.
     * @param groupId The group id to find.
     * @return The row index, or -1 if not found.
     */
    int rowForGroup(const QString& groupId) const;
    
    /**
     * @brief Get the bundle path at a specific index (for notebook cards).
     * @param index The model index.
     * @return The bundle path, or empty string if not a notebook card.
     */
    QString bundlePathAt(const QModelIndex& index) const;
    
    /**
     * @brief Get the NotebookInfo at a specific index (for notebook cards).
     * @param index The model index.
     * @return The NotebookInfo, or invalid one if not a notebook card.
     */
    NotebookInfo notebookAt(const QModelIndex& index) const;

signals:
    /**
     * @brief Emitted when the model data is reloaded.
     */
    void dataReloaded();
    
    /**
     * @brief Emitted when a group's collapsed state changes.
     * @param groupId The group that was toggled.
     * @param collapsed The new collapsed state.
     */
    void groupToggled(const QString& groupId, bool collapsed);

private:
    /**
     * @brief Build the display list from NotebookLibrary data.
     *
     * Creates group headers and notebook card items, respecting collapsed
     * group state. Notebooks that are no longer tracked by the library are
     * skipped.
     */
    void buildDisplayList();
    
    /**
     * @brief Compute a content signature for smart reload detection.
     *
     * The signature captures structural content (groups, members) but NOT
     * metadata (lastAccessed, lastModified).
     *
     * @return A string signature representing the current content.
     */
    QString computeContentSignature() const;
    
    // Internal item representation
    struct DisplayItem {
        ItemType type;
        QString groupId;       // For GroupHeaderItem
        QString groupName;     // For GroupHeaderItem
        int memberCount = 0;   // For GroupHeaderItem
        bool isUngrouped = false;  // For GroupHeaderItem
        NotebookInfo notebook; // For NotebookCardItem
    };
    
    QList<DisplayItem> m_displayList;
    
    // Group collapsed state (session-scoped, like StarredModel's folders)
    QMap<QString, bool> m_collapsedGroups;
    
    // Content signature for smart reload
    QString m_contentSignature;
};

#endif // GROUPMODEL_H
