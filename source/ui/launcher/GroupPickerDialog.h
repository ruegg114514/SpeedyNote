#ifndef GROUPPICKERDIALOG_H
#define GROUPPICKERDIALOG_H

#include <QDialog>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QLabel>
#include <QSet>

#include "../../core/NotebookLibrary.h"

/**
 * @brief Modal dialog for adding notebooks to a group.
 *
 * GroupPickerDialog shows every notebook the library tracks, with the ones
 * that already belong to the target group pre-checked. The user can search,
 * toggle notebooks, and confirm.
 *
 * The dialog is designed for touch input with large tap targets and
 * comfortable spacing.
 */
class GroupPickerDialog : public QDialog {
    Q_OBJECT

public:
    /**
     * @brief Construct the dialog for a given group.
     * @param groupId The group whose membership is being edited.
     * @param parent Parent widget.
     * @param dark Dark mode flag (the launcher applies its theme via a
     *             stylesheet, so the widget palette cannot be trusted to
     *             reflect the theme).
     */
    explicit GroupPickerDialog(const QString& groupId, QWidget* parent, bool dark);
    
    /**
     * @brief Get the bundle paths the user selected.
     * @return The selected notebook bundle paths, sorted for a stable order.
     */
    QStringList selectedBundlePaths() const;
    
    /**
     * @brief Get the id of the group being edited.
     *
     * This can differ from the id passed to the constructor if the user
     * created a new group from within the dialog.
     */
    QString groupId() const { return m_groupId; }
    
    /**
     * @brief Set dark mode for theming.
     * @param dark True for dark mode.
     */
    void setDarkMode(bool dark);
    
    /**
     * @brief Static convenience method to edit a group's membership.
     *
     * Shows the dialog and, if the user confirms, writes the new membership
     * into the library.
     *
     * @param groupId The group to edit.
     * @param parent Parent widget.
     * @param dark Dark mode flag.
     * @return True if the user confirmed (membership was written).
     */
    static bool editGroupMembers(const QString& groupId, QWidget* parent, bool dark);

private slots:
    void onSearchTextChanged(const QString& text);
    void onNotebookClicked(QListWidgetItem* item);
    void onCreateGroupClicked();
    void onUngroupedOnlyToggled(bool checked);
    
private:
    void setupUi();
    void applyTheme();
    void populateNotebooks();
    void filterNotebooks(const QString& text);
    void updateRowAppearance();
    
    /**
     * @brief Re-apply the search text and the Ungrouped-only filter.
     */
    void applyFilters();
    
    /**
     * @brief Create a list row for one notebook.
     */
    QListWidgetItem* createNotebookRow(const NotebookInfo& info);
    
    // UI components
    QLabel* m_titleLabel = nullptr;
    QPushButton* m_closeButton = nullptr;
    QLineEdit* m_searchInput = nullptr;
    QPushButton* m_ungroupedOnlyButton = nullptr;  ///< Toggle: only unfiled notebooks
    QListWidget* m_notebookList = nullptr;
    QPushButton* m_newGroupButton = nullptr;
    QPushButton* m_cancelButton = nullptr;
    QPushButton* m_okButton = nullptr;
    
    // State
    QString m_groupId;
    QString m_groupName;
    QSet<QString> m_selectedPaths;  ///< Bundle paths the user has checked
    QSet<QString> m_visiblePaths;   ///< Bundle paths currently shown (after filter)
    QSet<QString> m_ungroupedPaths; ///< Bundle paths that belong to no group
    bool m_ungroupedOnly = false;   ///< Whether the Ungrouped-only filter is on
    bool m_darkMode = false;
    
    // Item type markers (stored in Qt::UserRole + 1)
    enum ItemType {
        SectionHeader = 0,
        NotebookItem = 1
    };
    
    // Layout constants for touch-friendly UI
    static constexpr int ITEM_HEIGHT = 56;
    static constexpr int SECTION_HEADER_HEIGHT = 32;
    static constexpr int BUTTON_HEIGHT = 44;
    static constexpr int MARGIN = 16;
    static constexpr int SPACING = 12;
    static constexpr int SEARCH_HEIGHT = 44;
    static constexpr int DIALOG_MIN_WIDTH = 360;
    static constexpr int DIALOG_MIN_HEIGHT = 440;
};

#endif // GROUPPICKERDIALOG_H
