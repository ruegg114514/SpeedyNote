#include "GroupHeaderDelegate.h"
#include "../ThemeColors.h"

#include <QPainter>
#include <QFontMetrics>
#include <QStyleOptionViewItem>

GroupHeaderDelegate::GroupHeaderDelegate(QObject* parent)
    : QStyledItemDelegate(parent)
{
}

void GroupHeaderDelegate::paint(QPainter* painter, const QStyleOptionViewItem& option,
                                 const QModelIndex& index) const
{
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    
    paintGroupHeader(painter, option.rect, option, index);
    
    painter->restore();
}

QSize GroupHeaderDelegate::sizeHint(const QStyleOptionViewItem& option,
                                     const QModelIndex& index) const
{
    Q_UNUSED(option)
    Q_UNUSED(index)
    
    // Group headers span the full width of the view; the list view widens
    // this to the viewport width so they occupy their own row in IconMode.
    return QSize(100, HEADER_HEIGHT);
}

void GroupHeaderDelegate::setDarkMode(bool dark)
{
    if (m_darkMode != dark) {
        m_darkMode = dark;
    }
}

void GroupHeaderDelegate::paintGroupHeader(QPainter* painter, const QRect& rect,
                                           const QStyleOptionViewItem& option,
                                           const QModelIndex& index) const
{
    // Determine states from option
    bool pressed = option.state & QStyle::State_Sunken;
    bool hovered = option.state & QStyle::State_MouseOver;
    
    // === Background ===
    if (pressed || hovered) {
        QColor bgColor = backgroundColor(pressed, hovered);
        painter->fillRect(rect, bgColor);
    }
    
    // === Chevron (▶ or ▼) ===
    bool collapsed = index.data(IsCollapsedRole).toBool();
    
    painter->setPen(ThemeColors::chevron(m_darkMode));
    
    QFont chevronFont = painter->font();
    chevronFont.setPointSize(10);
    painter->setFont(chevronFont);
    
    QString chevron = collapsed ? "▶" : "▼";
    QRect chevronRect(rect.left() + CHEVRON_X, rect.top(), CHEVRON_WIDTH, rect.height());
    painter->drawText(chevronRect, Qt::AlignVCenter | Qt::AlignLeft, chevron);
    
    // === Group glyph ===
    const bool isUngrouped = index.data(IsUngroupedRole).toBool();
    
    QRect folderRect(rect.left() + FOLDER_ICON_X, 
                     rect.top() + (rect.height() - FOLDER_ICON_SIZE) / 2,
                     FOLDER_ICON_SIZE, FOLDER_ICON_SIZE);
    
    if (isUngrouped) {
        drawUngroupedGlyph(painter, folderRect);
    } else {
        painter->setPen(Qt::NoPen);
        painter->setBrush(ThemeColors::chevron(m_darkMode));
        // Folder body
        painter->drawRoundedRect(folderRect.adjusted(0, 4, 0, 0), 3, 3);
        // Folder tab
        painter->drawRoundedRect(QRect(folderRect.left(), folderRect.top(),
                                       FOLDER_ICON_SIZE / 2, 7), 2, 2);
    }
    
    // === Group name ===
    QString groupName = index.data(GroupNameRole).toString();
    if (groupName.isEmpty()) {
        groupName = index.data(Qt::DisplayRole).toString();
    }
    
    painter->setPen(ThemeColors::folderText(m_darkMode));
    
    QFont nameFont = painter->font();
    nameFont.setPointSize(13);
    nameFont.setBold(true);
    painter->setFont(nameFont);
    
    // Reserve room for the two trailing action buttons. The Ungrouped group
    // has neither, so its name may use the full width.
    const int nameRight = isUngrouped
        ? rect.right() - NAME_MARGIN_RIGHT
        : menuButtonRect(rect).left() - NAME_MARGIN_RIGHT;
    
    QRect nameRect(rect.left() + NAME_X, rect.top(),
                   qMax(40, nameRight - (rect.left() + NAME_X)), rect.height());
    
    QFontMetrics fm(nameFont);
    const QString elidedName = fm.elidedText(groupName, Qt::ElideRight, nameRect.width());
    painter->drawText(nameRect, Qt::AlignVCenter | Qt::AlignLeft, elidedName);
    
    // === Member count ===
    const int memberCount = index.data(GroupMemberCountRole).toInt();
    if (memberCount > 0) {
        painter->setPen(ThemeColors::textSecondary(m_darkMode));
        
        QFont countFont = painter->font();
        countFont.setPointSize(9);
        countFont.setBold(false);
        painter->setFont(countFont);
        
        const int nameWidth = fm.horizontalAdvance(elidedName);
        const int countX = rect.left() + NAME_X + nameWidth + 8;
        
        QRect countRect(countX, rect.top(),
                        qMax(0, nameRight - countX), rect.height());
        painter->drawText(countRect, Qt::AlignVCenter | Qt::AlignLeft,
                          tr("%1 notebooks").arg(memberCount));
    }
    
    // === Action buttons ===
    //
    // The Ungrouped group is a computed bucket: there is nothing to add to
    // it and nothing to rename or delete, so it gets no buttons.
    if (!isUngrouped) {
        drawAddButton(painter, addButtonRect(rect));
        drawMenuButton(painter, menuButtonRect(rect));
    }
    
    // === Bottom separator line ===
    painter->setPen(QPen(ThemeColors::folderSeparator(m_darkMode), 1));
    painter->drawLine(rect.left(), rect.bottom(), rect.right(), rect.bottom());
}

void GroupHeaderDelegate::drawUngroupedGlyph(QPainter* painter, const QRect& glyphRect) const
{
    // An open box: a body with a lid line across the top, reading as
    // "not filed anywhere yet".
    const QColor color = ThemeColors::chevron(m_darkMode);
    
    painter->setPen(QPen(color, 2));
    painter->setBrush(Qt::NoBrush);
    
    // Body: a square open at the top.
    QRect body = glyphRect.adjusted(1, 7, -1, -1);
    painter->drawRoundedRect(body, 3, 3);
    
    // Lid: a horizontal line across the top.
    painter->drawLine(glyphRect.left(), glyphRect.top() + 5,
                      glyphRect.right(), glyphRect.top() + 5);
}

void GroupHeaderDelegate::drawAddButton(QPainter* painter, const QRect& buttonRect) const
{
    // A "＋" glyph: vertical bar crossed by a horizontal bar.
    const QColor color = ThemeColors::textSecondary(m_darkMode);
    
    painter->setPen(Qt::NoPen);
    painter->setBrush(color);
    
    const int cx = buttonRect.center().x();
    const int cy = buttonRect.center().y();
    const int arm = 7;      // Half-length of each arm
    const int thickness = 2;
    
    // Horizontal arm
    painter->drawRoundedRect(QRect(cx - arm, cy - thickness / 2, arm * 2, thickness), 1, 1);
    // Vertical arm
    painter->drawRoundedRect(QRect(cx - thickness / 2, cy - arm, thickness, arm * 2), 1, 1);
}

void GroupHeaderDelegate::drawMenuButton(QPainter* painter, const QRect& buttonRect) const
{
    // Three vertical dots (⋮), matching the notebook card's menu button.
    QColor dotColor = ThemeColors::textSecondary(m_darkMode);
    painter->setPen(Qt::NoPen);
    painter->setBrush(dotColor);
    
    const int dotSize = 3;
    const int dotSpacing = 5;
    const int centerX = buttonRect.center().x();
    const int centerY = buttonRect.center().y();
    
    painter->drawEllipse(QPoint(centerX, centerY - dotSpacing), dotSize / 2, dotSize / 2);
    painter->drawEllipse(QPoint(centerX, centerY), dotSize / 2, dotSize / 2);
    painter->drawEllipse(QPoint(centerX, centerY + dotSpacing), dotSize / 2, dotSize / 2);
}

QRect GroupHeaderDelegate::addButtonRect(const QRect& headerRect)
{
    // "＋" sits immediately to the left of the "⋯" menu button.
    const QRect menuRect = menuButtonRect(headerRect);
    return QRect(menuRect.left() - ACTION_BUTTON_SIZE - ACTION_BUTTON_MARGIN,
                 headerRect.top() + (headerRect.height() - ACTION_BUTTON_SIZE) / 2,
                 ACTION_BUTTON_SIZE, ACTION_BUTTON_SIZE);
}

QRect GroupHeaderDelegate::menuButtonRect(const QRect& headerRect)
{
    return QRect(headerRect.right() - ACTION_BUTTON_MARGIN - ACTION_BUTTON_SIZE,
                 headerRect.top() + (headerRect.height() - ACTION_BUTTON_SIZE) / 2,
                 ACTION_BUTTON_SIZE, ACTION_BUTTON_SIZE);
}

QColor GroupHeaderDelegate::backgroundColor(bool pressed, bool hovered) const
{
    if (pressed) {
        return ThemeColors::pressed(m_darkMode);
    } else if (hovered) {
        return ThemeColors::itemHover(m_darkMode);
    }
    return Qt::transparent;
}
