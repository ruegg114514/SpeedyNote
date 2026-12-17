#ifndef GROUPHEADERDELEGATE_H
#define GROUPHEADERDELEGATE_H

#include <QStyledItemDelegate>

/**
 * @brief Custom delegate for rendering group headers in the Groups view.
 *
 * This delegate paints group section headers with:
 * - An expand/collapse chevron
 * - A folder glyph
 * - The group name and its member count
 * - Two trailing action buttons: "＋" (add notebooks to this group) and
 *   "⋯" (group context menu)
 * - A bottom separator line
 *
 * The action button rectangles are exposed through addButtonRect() and
 * menuButtonRect() so the list view can detect taps on them and route them
 * to the right handler instead of toggling the group.
 */
class GroupHeaderDelegate : public QStyledItemDelegate {
    Q_OBJECT

public:
    explicit GroupHeaderDelegate(QObject* parent = nullptr);
    
    void paint(QPainter* painter, const QStyleOptionViewItem& option,
               const QModelIndex& index) const override;
               
    QSize sizeHint(const QStyleOptionViewItem& option,
                   const QModelIndex& index) const override;
    
    /**
     * @brief Set dark mode for theming.
     * @param dark True for dark theme colors.
     */
    void setDarkMode(bool dark);
    
    /**
     * @brief Check if dark mode is enabled.
     */
    bool isDarkMode() const { return m_darkMode; }
    
    /**
     * @brief Get the rectangle of the "＋" (add notebooks) button.
     * @param headerRect The bounding rectangle of the group header.
     * @return The rectangle where the add button is painted.
     */
    static QRect addButtonRect(const QRect& headerRect);
    
    /**
     * @brief Get the rectangle of the "⋯" (context menu) button.
     * @param headerRect The bounding rectangle of the group header.
     * @return The rectangle where the menu button is painted.
     */
    static QRect menuButtonRect(const QRect& headerRect);

public:
    // Data roles used by this delegate
    // These MUST match the roles defined in GroupModel
    enum DataRoles {
        GroupIdRole = Qt::UserRole + 250,  // QString: group id
        GroupNameRole,                     // QString: group display name
        IsCollapsedRole,                   // bool: whether group is collapsed
        GroupMemberCountRole,              // int: number of notebooks in group
        IsUngroupedRole,                   // bool: the built-in Ungrouped group
    };

private:
    /**
     * @brief Paint a group header.
     */
    void paintGroupHeader(QPainter* painter, const QRect& rect,
                           const QStyleOptionViewItem& option,
                           const QModelIndex& index) const;
    
    /**
     * @brief Get background color based on state and dark mode.
     */
    QColor backgroundColor(bool pressed, bool hovered) const;
    
    /**
     * @brief Draw a small rounded-square "add" glyph.
     */
    void drawAddButton(QPainter* painter, const QRect& buttonRect) const;
    
    /**
     * @brief Draw the three vertical dots of the menu button.
     */
    void drawMenuButton(QPainter* painter, const QRect& buttonRect) const;
    
    /**
     * @brief Draw the "unfiled"/inbox glyph used by the Ungrouped group.
     *
     * The Ungrouped group is a computed bucket rather than a real folder, so
     * it gets its own mark instead of the folder tab.
     */
    void drawUngroupedGlyph(QPainter* painter, const QRect& glyphRect) const;
    
    bool m_darkMode = false;
    
    // Layout constants
    static constexpr int HEADER_HEIGHT = 48;
    static constexpr int CHEVRON_X = 8;
    static constexpr int CHEVRON_WIDTH = 20;
    static constexpr int FOLDER_ICON_X = 30;
    static constexpr int FOLDER_ICON_SIZE = 20;
    static constexpr int NAME_X = 58;
    static constexpr int NAME_MARGIN_RIGHT = 8;
    
    // Action button dimensions
    static constexpr int ACTION_BUTTON_SIZE = 30;
    static constexpr int ACTION_BUTTON_MARGIN = 4;
};

#endif // GROUPHEADERDELEGATE_H
