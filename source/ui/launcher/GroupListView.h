#ifndef GROUPLISTVIEW_H
#define GROUPLISTVIEW_H

#include "KineticListView.h"

class GroupModel;

/**
 * @brief List view for the Groups view, with kinetic scrolling and long-press.
 *
 * Inherits from KineticListView for kinetic scrolling and long-press detection.
 * Handles:
 * - Group headers (expand/collapse on click, context menu on long-press)
 * - The "＋" button on a group header (add notebooks to that group)
 * - The "⋯" button on a group header (group context menu)
 * - Notebook cards with 3-dot menu button detection
 *
 * Works with GroupModel, NotebookCardDelegate, and GroupHeaderDelegate.
 */
class GroupListView : public KineticListView {
    Q_OBJECT

public:
    explicit GroupListView(QWidget* parent = nullptr);
    
    /**
     * @brief Set the GroupModel for this view.
     * Needed for group toggle functionality.
     */
    void setGroupModel(GroupModel* model);

signals:
    /**
     * @brief Emitted when a notebook card is clicked/tapped (not on menu button).
     */
    void notebookClicked(const QString& bundlePath);
    
    /**
     * @brief Emitted when the 3-dot menu button or right-click on a notebook card.
     */
    void notebookMenuRequested(const QString& bundlePath, const QPoint& globalPos);
    
    /**
     * @brief Emitted when a group header is clicked/tapped (toggles collapse).
     */
    void groupClicked(const QString& groupId);
    
    /**
     * @brief Emitted when the "＋" button on a group header is tapped.
     * @param groupId The group to add notebooks to.
     */
    void groupAddRequested(const QString& groupId);
    
    /**
     * @brief Emitted when the "⋯" button on a group header is tapped.
     * @param groupId The group whose menu was requested.
     * @param globalPos Where to place the menu.
     */
    void groupMenuRequested(const QString& groupId, const QPoint& globalPos);
    
    /**
     * @brief Emitted when a group header is long-pressed or right-clicked.
     */
    void groupLongPressed(const QString& groupId, const QPoint& globalPos);

protected:
    void handleItemTap(const QModelIndex& index, const QPoint& pos) override;
    void handleRightClick(const QModelIndex& index, const QPoint& globalPos) override;
    void handleLongPress(const QModelIndex& index, const QPoint& globalPos) override;

private:
    bool isGroupHeader(const QModelIndex& index) const;
    QString groupIdForIndex(const QModelIndex& index) const;
    QString bundlePathForIndex(const QModelIndex& index) const;
    bool isOnMenuButton(const QModelIndex& index, const QPoint& pos) const;
    
    /**
     * @brief Check whether a tap landed on one of a group header's action
     *        buttons, and emit the matching signal.
     * @return True if the tap was consumed by an action button.
     */
    bool handleGroupHeaderAction(const QModelIndex& index, const QPoint& pos);
    
    GroupModel* m_groupModel = nullptr;
};

#endif // GROUPLISTVIEW_H
