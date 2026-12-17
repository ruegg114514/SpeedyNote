#include "GroupsView.h"
#include "GroupListView.h"
#include "GroupModel.h"
#include "GroupHeaderDelegate.h"
#include "NotebookCardDelegate.h"
#include "../ThemeColors.h"
#include "../../core/NotebookLibrary.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QShowEvent>
#include <QInputDialog>
#include <QMessageBox>
#include <QPainter>
#include <QStyledItemDelegate>

// ============================================================================
// CompositeGroupsDelegate - dispatches to group-header / notebook-card delegates
// ============================================================================

/**
 * @brief Composite delegate that handles both group headers and notebook cards.
 *
 * QListView only supports a single item delegate. This composite delegate
 * checks the ItemTypeRole and dispatches painting/sizeHint to the appropriate
 * specialized delegate (GroupHeaderDelegate or NotebookCardDelegate).
 *
 * For group headers, returns a wide sizeHint so they span the full viewport
 * width, forcing them onto their own row in IconMode.
 */
class CompositeGroupsDelegate : public QStyledItemDelegate {
public:
    CompositeGroupsDelegate(NotebookCardDelegate* cardDelegate,
                            GroupHeaderDelegate* groupDelegate,
                            QListView* listView,
                            QObject* parent = nullptr)
        : QStyledItemDelegate(parent)
        , m_cardDelegate(cardDelegate)
        , m_groupDelegate(groupDelegate)
        , m_listView(listView)
    {
    }
    
    void paint(QPainter* painter, const QStyleOptionViewItem& option,
               const QModelIndex& index) const override
    {
        int itemType = index.data(GroupModel::ItemTypeRole).toInt();
        
        if (itemType == GroupModel::GroupHeaderItem) {
            m_groupDelegate->paint(painter, option, index);
        } else {
            m_cardDelegate->paint(painter, option, index);
        }
    }
    
    QSize sizeHint(const QStyleOptionViewItem& option,
                   const QModelIndex& index) const override
    {
        int itemType = index.data(GroupModel::ItemTypeRole).toInt();
        
        if (itemType == GroupModel::GroupHeaderItem) {
            // Group headers should span the full viewport width
            // This forces them onto their own row in IconMode
            QSize baseSize = m_groupDelegate->sizeHint(option, index);
            int viewportWidth = m_listView ? m_listView->viewport()->width() : 600;
            // Subtract spacing to account for IconMode margins
            int headerWidth = qMax(viewportWidth - 24, baseSize.width());
            return QSize(headerWidth, baseSize.height());
        } else {
            return m_cardDelegate->sizeHint(option, index);
        }
    }
    
    void setDarkMode(bool dark)
    {
        m_cardDelegate->setDarkMode(dark);
        m_groupDelegate->setDarkMode(dark);
    }

private:
    NotebookCardDelegate* m_cardDelegate;
    GroupHeaderDelegate* m_groupDelegate;
    QListView* m_listView;
};

// ============================================================================
// GroupsView
// ============================================================================

GroupsView::GroupsView(QWidget* parent)
    : QWidget(parent)
{
    setupUi();
    
    // Initial load
    reload();
}

void GroupsView::setupUi()
{
    auto* mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(CONTENT_MARGIN, 0, CONTENT_MARGIN, CONTENT_MARGIN);
    mainLayout->setSpacing(0);
    
    // === Header: title + summary + "new group" button ===
    m_header = new QWidget(this);
    auto* headerLayout = new QHBoxLayout(m_header);
    headerLayout->setContentsMargins(0, 0, 0, 0);
    headerLayout->setSpacing(10);
    
    m_titleLabel = new QLabel(tr("Groups"), m_header);
    QFont titleFont = m_titleLabel->font();
    titleFont.setPointSize(15);
    titleFont.setBold(true);
    m_titleLabel->setFont(titleFont);
    
    m_summaryLabel = new QLabel(m_header);
    QFont summaryFont = m_summaryLabel->font();
    summaryFont.setPointSize(10);
    m_summaryLabel->setFont(summaryFont);
    m_summaryLabel->setStyleSheet(QString("color: %1;")
                                  .arg(ThemeColors::textSecondary(m_darkMode).name()));
    
    m_newGroupButton = new QPushButton(tr("+ New Group"), m_header);
    m_newGroupButton->setFixedHeight(36);
    m_newGroupButton->setCursor(Qt::PointingHandCursor);
    connect(m_newGroupButton, &QPushButton::clicked,
            this, &GroupsView::onCreateGroupClicked);
    
    headerLayout->addWidget(m_titleLabel);
    headerLayout->addWidget(m_summaryLabel);
    headerLayout->addStretch(1);
    headerLayout->addWidget(m_newGroupButton);
    
    mainLayout->addWidget(m_header);
    mainLayout->addSpacing(4);
    
    // === Model ===
    m_model = new GroupModel(this);
    
    // Connect model reload signal to update empty state visibility
    connect(m_model, &GroupModel::dataReloaded, this, &GroupsView::updateEmptyState);
    
    // === List View (create first so delegate can reference it) ===
    m_listView = new GroupListView(this);
    m_listView->setObjectName("GroupsListView");
    
    // === Delegates ===
    m_cardDelegate = new NotebookCardDelegate(this);
    m_groupDelegate = new GroupHeaderDelegate(this);
    
    auto* compositeDelegate = new CompositeGroupsDelegate(
        m_cardDelegate, m_groupDelegate, m_listView, this);
    
    m_listView->setGroupModel(m_model);
    m_listView->setItemDelegate(compositeDelegate);
    
    // Connect thumbnail updates
    connect(NotebookLibrary::instance(), &NotebookLibrary::thumbnailUpdated,
            m_cardDelegate, &NotebookCardDelegate::invalidateThumbnail);
    
    // Connect list view signals
    connect(m_listView, &GroupListView::notebookClicked,
            this, &GroupsView::onNotebookClicked);
    connect(m_listView, &GroupListView::notebookMenuRequested,
            this, &GroupsView::onNotebookMenuRequested);
    connect(m_listView, &GroupListView::groupAddRequested,
            this, &GroupsView::onGroupAddRequested);
    connect(m_listView, &GroupListView::groupMenuRequested,
            this, &GroupsView::onGroupMenuRequested);
    
    mainLayout->addWidget(m_listView, 1);
    
    // === Empty State Label ===
    m_emptyLabel = new QLabel(this);
    m_emptyLabel->setObjectName("EmptyLabel");
    m_emptyLabel->setAlignment(Qt::AlignCenter);
    m_emptyLabel->setWordWrap(true);
    m_emptyLabel->setText(tr("No groups yet.\n\nTap \"+ New Group\" to create your first group.\n"
                             "Notebooks you have not filed yet stay in \"Ungrouped\"."));
    
    QFont font = m_emptyLabel->font();
    font.setPointSize(12);
    m_emptyLabel->setFont(font);
    
    mainLayout->addWidget(m_emptyLabel, 1);
    
    // Initial state
    updateEmptyState();
}

void GroupsView::reload()
{
    // ANDROID FIX: Only reload if visible to avoid visual artifacts.
    // When NotebookLibrary::libraryChanged is emitted (e.g., when opening a
    // notebook updates lastAccessed time), rebuilding the entire view causes
    // visual artifacts.
    //
    // If not visible, defer the reload until the view becomes visible via
    // showEvent.
    if (!isVisible()) {
        m_needsReload = true;
        return;
    }
    
    m_needsReload = false;
    
    // Model handles smart reload (checks content signature internally)
    m_model->reload();
    
    updateEmptyState();
}

void GroupsView::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    
    // Perform deferred reload if needed
    if (m_needsReload) {
        m_needsReload = false;
        m_model->reload();
        updateEmptyState();
    }
}

void GroupsView::setDarkMode(bool dark)
{
    if (m_darkMode != dark) {
        m_darkMode = dark;
        
        // Update delegates
        m_cardDelegate->setDarkMode(dark);
        m_groupDelegate->setDarkMode(dark);
        
        // Update label colors
        QPalette pal = m_emptyLabel->palette();
        pal.setColor(QPalette::WindowText, dark ? QColor(150, 150, 150) : QColor(120, 120, 120));
        m_emptyLabel->setPalette(pal);
        
        m_summaryLabel->setStyleSheet(QString("color: %1;")
                                      .arg(ThemeColors::textSecondary(m_darkMode).name()));
        
        // Trigger repaint of visible items
        m_listView->viewport()->update();
    }
}

void GroupsView::scrollToGroup(const QString& groupId)
{
    if (groupId.isEmpty()) {
        return;
    }
    
    // Ensure the group is expanded so the user can see its contents
    if (m_model->isGroupCollapsed(groupId)) {
        m_model->setGroupCollapsed(groupId, false);
    }
    
    const int row = m_model->rowForGroup(groupId);
    if (row >= 0) {
        const QModelIndex groupIndex = m_model->index(row);
        m_listView->scrollTo(groupIndex, QAbstractItemView::PositionAtTop);
    }
}

void GroupsView::updateEmptyState()
{
    const NotebookLibrary* lib = NotebookLibrary::instance();
    const QList<NotebookGroup> groups = lib->groups();
    const int ungroupedCount = lib->ungroupedNotebooks().size();
    
    // The list is worth showing when there is at least one group or at least
    // one notebook waiting to be filed.
    const bool hasContent = !groups.isEmpty() || ungroupedCount > 0;
    m_listView->setVisible(hasContent);
    m_emptyLabel->setVisible(!hasContent);
    
    // Summary line: "N groups · M notebooks"
    if (hasContent) {
        int totalMembers = 0;
        for (const NotebookGroup& group : groups) {
            totalMembers += group.bundlePaths.size();
        }
        m_summaryLabel->setText(tr("%1 groups · %2 notebooks")
                                .arg(groups.size())
                                .arg(totalMembers));
    } else {
        m_summaryLabel->clear();
    }
}

// -----------------------------------------------------------------------------
// Slots
// -----------------------------------------------------------------------------

void GroupsView::onNotebookClicked(const QString& bundlePath)
{
    emit notebookClicked(bundlePath);
}

void GroupsView::onNotebookMenuRequested(const QString& bundlePath, const QPoint& globalPos)
{
    emit notebookMenuRequested(bundlePath, globalPos);
}
void GroupsView::onGroupAddRequested(const QString& groupId)
{
    emit groupAddRequested(groupId);
}

void GroupsView::onGroupMenuRequested(const QString& groupId, const QPoint& globalPos)
{
    emit groupMenuRequested(groupId, globalPos);
}

void GroupsView::onCreateGroupClicked()
{
    bool ok;
    const QString name = QInputDialog::getText(this, tr("New Group"),
                                               tr("Group name:"),
                                               QLineEdit::Normal, QString(), &ok);
    if (!ok) {
        return;
    }
    
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty()) {
        return;
    }
    
    const QString groupId = NotebookLibrary::instance()->createGroup(
        trimmed, GroupModel::ungroupedName());
    if (groupId.isEmpty()) {
        // The name was either taken already or reserved for the Ungrouped
        // section - say which, so the user knows what to change.
        const bool reserved = trimmed == GroupModel::ungroupedName();
        QMessageBox::warning(this, tr("New Group"),
                             reserved
                                 ? tr("\"%1\" is reserved for the Ungrouped section. "
                                     "Please choose another name.").arg(trimmed)
                                 : tr("A group named \"%1\" already exists.").arg(trimmed));
        return;
    }
    
    reload();
}
