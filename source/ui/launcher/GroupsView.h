#ifndef GROUPSVIEW_H
#define GROUPSVIEW_H

#include <QWidget>
#include <QLabel>
#include <QPushButton>

class GroupListView;
class GroupModel;
class NotebookCardDelegate;
class GroupHeaderDelegate;

/**
 * @brief The Groups view - the launcher's default landing page.
 *
 * GroupsView shows the user's notebook groups as collapsible sections, each
 * containing the notebook cards of its members. It is the fourth navigation
 * entry in the launcher sidebar and the view the launcher opens on.
 *
 * Features:
 * - Collapsible group sections
 * - Virtualized list of group headers and notebook cards (Model/View)
 * - A "＋" button on each group header to add notebooks to that group
 * - A "⋯" button on each group header for the group context menu
 * - Touch-friendly scrolling with kinetic momentum
 * - Dark mode support
 * - Smart reload (skips rebuild if only metadata changed)
 */
class GroupsView : public QWidget {
    Q_OBJECT

public:
    explicit GroupsView(QWidget* parent = nullptr);
    
    /**
     * @brief Reload data from NotebookLibrary.
     * Uses smart reload - skips rebuild if only metadata changed.
     */
    void reload();
    
    /**
     * @brief Set dark mode for theming.
     */
    void setDarkMode(bool dark);
    
    /**
     * @brief Scroll to a group and expand it if collapsed.
     * @param groupId The group to scroll to.
     */
    void scrollToGroup(const QString& groupId);

protected:
    void showEvent(QShowEvent* event) override;

signals:
    /**
     * @brief Emitted when a notebook card is clicked.
     */
    void notebookClicked(const QString& bundlePath);
    
    /**
     * @brief Emitted when the 3-dot menu button on a notebook card is clicked,
     * or when a notebook card is right-clicked or long-pressed.
     * @param bundlePath The notebook that was tapped.
     * @param globalPos Where the menu should be placed.
     */
    void notebookMenuRequested(const QString& bundlePath, const QPoint& globalPos);
    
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

private slots:
    void onNotebookClicked(const QString& bundlePath);
    void onNotebookMenuRequested(const QString& bundlePath, const QPoint& globalPos);
    void onGroupAddRequested(const QString& groupId);
    void onGroupMenuRequested(const QString& groupId, const QPoint& globalPos);
    void onCreateGroupClicked();

private:
    void setupUi();
    void updateEmptyState();
    
    // Model/View components
    GroupListView* m_listView = nullptr;
    GroupModel* m_model = nullptr;
    NotebookCardDelegate* m_cardDelegate = nullptr;
    GroupHeaderDelegate* m_groupDelegate = nullptr;
    
    // Header (title + "new group" button)
    QWidget* m_header = nullptr;
    QLabel* m_titleLabel = nullptr;
    QLabel* m_summaryLabel = nullptr;
    QPushButton* m_newGroupButton = nullptr;
    
    // Empty state
    QLabel* m_emptyLabel = nullptr;
    
    bool m_darkMode = false;
    bool m_needsReload = false;  // Deferred reload flag for when view becomes visible
    
    // Layout constants
    static constexpr int CONTENT_MARGIN = 16;
    static constexpr int HEADER_HEIGHT = 56;
};

#endif // GROUPSVIEW_H
