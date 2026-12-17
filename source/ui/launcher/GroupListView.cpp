#include "GroupListView.h"
#include "GroupModel.h"
#include "GroupHeaderDelegate.h"
#include "NotebookCardDelegate.h"
#include "../../core/NotebookLibrary.h"

GroupListView::GroupListView(QWidget* parent)
    : KineticListView(parent)
{
    // Configure view for mixed content (group headers + notebook cards grid)
    // Use IconMode for grid layout of notebook cards.
    // Group headers return a wide sizeHint (viewport width) so they span their own row.
    setViewMode(QListView::IconMode);
    setFlow(QListView::LeftToRight);
    setWrapping(true);
    setResizeMode(QListView::Adjust);
    setSpacing(12);  // Match GRID_SPACING
    setUniformItemSizes(false);  // Different sizes for headers vs cards
    
    // Visual settings
    setSelectionMode(QAbstractItemView::SingleSelection);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    setFrameShape(QFrame::NoFrame);
    
    // Disable Qt's native selection highlight - delegate handles selection drawing
    // This prevents rectangular selection from showing around rounded cards
    setStyleSheet("QListView::item:selected { background: transparent; }"
                  "QListView::item:selected:active { background: transparent; }");
    
    // Enable mouse tracking for hover effects
    setMouseTracking(true);
    viewport()->setMouseTracking(true);
}

void GroupListView::setGroupModel(GroupModel* model)
{
    m_groupModel = model;
    setModel(model);
}

// -----------------------------------------------------------------------------
// Private Helpers
// -----------------------------------------------------------------------------

bool GroupListView::isGroupHeader(const QModelIndex& index) const
{
    if (!index.isValid()) {
        return false;
    }
    int itemType = index.data(GroupModel::ItemTypeRole).toInt();
    return itemType == GroupModel::GroupHeaderItem;
}

QString GroupListView::groupIdForIndex(const QModelIndex& index) const
{
    if (!index.isValid()) {
        return QString();
    }
    return index.data(GroupModel::GroupIdRole).toString();
}

QString GroupListView::bundlePathForIndex(const QModelIndex& index) const
{
    if (!index.isValid()) {
        return QString();
    }
    return index.data(GroupModel::BundlePathRole).toString();
}

bool GroupListView::isOnMenuButton(const QModelIndex& index, const QPoint& pos) const
{
    if (!index.isValid() || isGroupHeader(index)) {
        return false;  // Only notebook cards have menu buttons
    }
    
    QRect itemRect = visualRect(index);
    QRect menuRect = NotebookCardDelegate::menuButtonRect(itemRect);
    
    // Add some padding for easier clicking
    constexpr int HIT_PADDING = 8;
    menuRect.adjust(-HIT_PADDING, -HIT_PADDING, HIT_PADDING, HIT_PADDING);
    
    return menuRect.contains(pos);
}

bool GroupListView::handleGroupHeaderAction(const QModelIndex& index, const QPoint& pos)
{
    if (!isGroupHeader(index)) {
        return false;
    }
    
    const QString groupId = groupIdForIndex(index);
    if (groupId.isEmpty()) {
        return false;
    }
    
    // The Ungrouped group is a computed bucket - it has no action buttons,
    // so a tap on it only toggles the collapse state.
    if (NotebookLibrary::isUngroupedId(groupId)) {
        return false;
    }
    
    const QRect headerRect = visualRect(index);
    
    constexpr int HIT_PADDING = 6;
    
    QRect addRect = GroupHeaderDelegate::addButtonRect(headerRect);
    addRect.adjust(-HIT_PADDING, -HIT_PADDING, HIT_PADDING, HIT_PADDING);
    if (addRect.contains(pos)) {
        emit groupAddRequested(groupId);
        return true;
    }
    
    QRect menuRect = GroupHeaderDelegate::menuButtonRect(headerRect);
    menuRect.adjust(-HIT_PADDING, -HIT_PADDING, HIT_PADDING, HIT_PADDING);
    if (menuRect.contains(pos)) {
        emit groupMenuRequested(groupId, viewport()->mapToGlobal(pos));
        return true;
    }
    
    return false;
}

// -----------------------------------------------------------------------------
// Event Handlers
// -----------------------------------------------------------------------------

void GroupListView::handleItemTap(const QModelIndex& index, const QPoint& pos)
{
    if (!index.isValid()) return;
    
    if (isGroupHeader(index)) {
        // The action buttons take priority over the collapse toggle.
        if (handleGroupHeaderAction(index, pos)) {
            return;
        }
        
        // Group header: toggle collapsed state
        const QString groupId = groupIdForIndex(index);
        if (!groupId.isEmpty()) {
            if (m_groupModel) {
                m_groupModel->toggleGroup(groupId);
            }
            emit groupClicked(groupId);
        }
    } else {
        // Notebook card
        const QString bundlePath = bundlePathForIndex(index);
        if (!bundlePath.isEmpty()) {
            // Check if tap was on the card's 3-dot menu button
            if (isOnMenuButton(index, pos)) {
                emit notebookMenuRequested(bundlePath, viewport()->mapToGlobal(pos));
            } else {
                emit notebookClicked(bundlePath);
            }
        }
    }
}

void GroupListView::handleRightClick(const QModelIndex& index, const QPoint& globalPos)
{
    if (!index.isValid()) return;
    
    if (isGroupHeader(index)) {
        const QString groupId = groupIdForIndex(index);
        if (!groupId.isEmpty() && !NotebookLibrary::isUngroupedId(groupId)) {
            emit groupLongPressed(groupId, globalPos);
        }
    } else {
        const QString bundlePath = bundlePathForIndex(index);
        if (!bundlePath.isEmpty()) {
            emit notebookMenuRequested(bundlePath, globalPos);
        }
    }
}

void GroupListView::handleLongPress(const QModelIndex& index, const QPoint& globalPos)
{
    if (!index.isValid()) return;
    
    if (isGroupHeader(index)) {
        const QString groupId = groupIdForIndex(index);
        if (!groupId.isEmpty() && !NotebookLibrary::isUngroupedId(groupId)) {
            emit groupLongPressed(groupId, globalPos);
        }
    } else {
        const QString bundlePath = bundlePathForIndex(index);
        if (!bundlePath.isEmpty()) {
            emit notebookMenuRequested(bundlePath, globalPos);
        }
    }
}
