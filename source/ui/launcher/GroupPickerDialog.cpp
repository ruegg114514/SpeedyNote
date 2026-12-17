#include "GroupPickerDialog.h"
#include "GroupModel.h"
#include "../ThemeColors.h"
#include "../../core/NotebookLibrary.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QScrollBar>
#include <QInputDialog>
#include <QMessageBox>
#include <QApplication>
#include <QScreen>
#include <QFileInfo>

GroupPickerDialog::GroupPickerDialog(const QString& groupId, QWidget* parent, bool dark)
    : QDialog(parent)
    , m_groupId(groupId)
    , m_darkMode(dark)
{
    NotebookLibrary* lib = NotebookLibrary::instance();
    const NotebookGroup group = lib->groupById(groupId);
    m_groupName = group.name;
    
    // Pre-check the notebooks that already belong to this group.
    for (const QString& path : group.bundlePaths) {
        m_selectedPaths.insert(path);
    }
    
    setWindowTitle(tr("Add to Group"));
    setModal(true);
    
    // Set minimum size for usability
    setMinimumSize(DIALOG_MIN_WIDTH, DIALOG_MIN_HEIGHT);
    
    // Prefer a comfortable size on larger screens
    if (parent) {
        QSize parentSize = parent->size();
        int preferredWidth = qMin(440, parentSize.width() - 40);
        int preferredHeight = qMin(560, parentSize.height() - 80);
        resize(preferredWidth, preferredHeight);
    } else {
        resize(420, 540);
    }
    
    setupUi();
    populateNotebooks();
    applyTheme();
}

void GroupPickerDialog::setupUi()
{
    auto* mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(MARGIN, MARGIN, MARGIN, MARGIN);
    mainLayout->setSpacing(SPACING);
    
    // === Header: Title + Close Button ===
    auto* headerLayout = new QHBoxLayout();
    headerLayout->setSpacing(8);
    
    m_titleLabel = new QLabel(this);
    QFont titleFont = m_titleLabel->font();
    titleFont.setPointSize(15);
    titleFont.setBold(true);
    m_titleLabel->setFont(titleFont);
    m_titleLabel->setText(tr("Add to \"%1\"").arg(m_groupName));
    
    m_closeButton = new QPushButton("✕", this);
    m_closeButton->setFixedSize(36, 36);
    m_closeButton->setFlat(true);
    m_closeButton->setCursor(Qt::PointingHandCursor);
    connect(m_closeButton, &QPushButton::clicked, this, &QDialog::reject);
    
    headerLayout->addWidget(m_titleLabel, 1);
    headerLayout->addWidget(m_closeButton);
    mainLayout->addLayout(headerLayout);
    
    // === Search Input + Ungrouped-only filter ===
    auto* searchRow = new QHBoxLayout();
    searchRow->setSpacing(8);
    
    m_searchInput = new QLineEdit(this);
    m_searchInput->setPlaceholderText(tr("Search notebooks..."));
    m_searchInput->setFixedHeight(SEARCH_HEIGHT);
    m_searchInput->setClearButtonEnabled(true);
    
    QFont searchFont = m_searchInput->font();
    searchFont.setPointSize(14);
    m_searchInput->setFont(searchFont);
    
    connect(m_searchInput, &QLineEdit::textChanged,
            this, &GroupPickerDialog::onSearchTextChanged);
    
    // A toggle that narrows the list to the notebooks that are not filed
    // anywhere yet - the ones the "Ungrouped" bucket shows.
    m_ungroupedOnlyButton = new QPushButton(tr("Ungrouped only"), this);
    m_ungroupedOnlyButton->setFixedHeight(SEARCH_HEIGHT);
    m_ungroupedOnlyButton->setCheckable(true);
    m_ungroupedOnlyButton->setChecked(false);
    m_ungroupedOnlyButton->setCursor(Qt::PointingHandCursor);
    m_ungroupedOnlyButton->setToolTip(
        tr("Show only notebooks that do not belong to any group yet"));
    connect(m_ungroupedOnlyButton, &QPushButton::toggled,
            this, &GroupPickerDialog::onUngroupedOnlyToggled);
    
    searchRow->addWidget(m_searchInput, 1);
    searchRow->addWidget(m_ungroupedOnlyButton);
    mainLayout->addLayout(searchRow);
    
    // === Notebook List ===
    m_notebookList = new QListWidget(this);
    m_notebookList->setFrameShape(QFrame::NoFrame);
    m_notebookList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_notebookList->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    m_notebookList->setSelectionMode(QAbstractItemView::NoSelection);
    m_notebookList->setSpacing(2);
    
    connect(m_notebookList, &QListWidget::itemClicked,
            this, &GroupPickerDialog::onNotebookClicked);
    mainLayout->addWidget(m_notebookList, 1);  // Stretch to fill
    
    // === Bottom Buttons ===
    auto* buttonLayout = new QHBoxLayout();
    buttonLayout->setSpacing(SPACING);
    
    m_newGroupButton = new QPushButton(tr("+ New Group"), this);
    m_newGroupButton->setFixedHeight(BUTTON_HEIGHT);
    m_newGroupButton->setCursor(Qt::PointingHandCursor);
    connect(m_newGroupButton, &QPushButton::clicked,
            this, &GroupPickerDialog::onCreateGroupClicked);
    
    m_cancelButton = new QPushButton(tr("Cancel"), this);
    m_cancelButton->setFixedHeight(BUTTON_HEIGHT);
    m_cancelButton->setCursor(Qt::PointingHandCursor);
    connect(m_cancelButton, &QPushButton::clicked, this, &QDialog::reject);
    
    m_okButton = new QPushButton(tr("OK"), this);
    m_okButton->setFixedHeight(BUTTON_HEIGHT);
    m_okButton->setCursor(Qt::PointingHandCursor);
    m_okButton->setDefault(true);
    connect(m_okButton, &QPushButton::clicked, this, &QDialog::accept);
    
    buttonLayout->addWidget(m_newGroupButton, 1);
    buttonLayout->addWidget(m_cancelButton);
    buttonLayout->addWidget(m_okButton);
    mainLayout->addLayout(buttonLayout);
}

void GroupPickerDialog::applyTheme()
{
    QColor bgColor = ThemeColors::background(m_darkMode);
    QColor textColor = ThemeColors::textPrimary(m_darkMode);
    QColor secondaryText = ThemeColors::textSecondary(m_darkMode);
    QColor borderColor = ThemeColors::border(m_darkMode);
    QColor hoverColor = ThemeColors::itemHover(m_darkMode);
    QColor pressedColor = ThemeColors::pressed(m_darkMode);
    QColor accentColor = ThemeColors::selectionBorder(m_darkMode);
    
    // Dialog background
    setStyleSheet(QString("QDialog { background-color: %1; }").arg(bgColor.name()));
    
    // Title
    m_titleLabel->setStyleSheet(QString("color: %1;").arg(textColor.name()));
    
    // Close button
    m_closeButton->setStyleSheet(QString(
        "QPushButton { color: %1; border: none; background: transparent; border-radius: 18px; }"
        "QPushButton:hover { background: %2; }"
        "QPushButton:pressed { background: %3; }"
    ).arg(textColor.name(), hoverColor.name(), pressedColor.name()));
    
    // Search input
    m_searchInput->setStyleSheet(QString(
        "QLineEdit {"
        "  background-color: %1;"
        "  color: %2;"
        "  border: 1px solid %3;"
        "  border-radius: 8px;"
        "  padding: 8px 12px;"
        "}"
        "QLineEdit:focus {"
        "  border: 2px solid %4;"
        "}"
    ).arg(ThemeColors::backgroundAlt(m_darkMode).name(),
          textColor.name(),
          borderColor.name(),
          accentColor.name()));
    
    // List - touch-friendly styling
    m_notebookList->setStyleSheet(QString(
        "QListWidget {"
        "  background-color: transparent;"
        "  border: none;"
        "}"
        "QListWidget::item {"
        "  background-color: transparent;"
        "  color: %1;"
        "  border-radius: 8px;"
        "}"
        "QListWidget::item:hover {"
        "  background-color: %2;"
        "}"
    ).arg(textColor.name(), hoverColor.name()));
    
    // Scrollbar styling
    m_notebookList->verticalScrollBar()->setStyleSheet(QString(
        "QScrollBar:vertical {"
        "  background: transparent;"
        "  width: 8px;"
        "  margin: 0;"
        "}"
        "QScrollBar::handle:vertical {"
        "  background: %1;"
        "  border-radius: 4px;"
        "  min-height: 30px;"
        "}"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {"
        "  height: 0;"
        "}"
    ).arg(borderColor.name()));
    
    // Buttons
    QString buttonStyle = QString(
        "QPushButton {"
        "  background-color: %1;"
        "  color: %2;"
        "  border: 1px solid %3;"
        "  border-radius: 8px;"
        "  padding: 8px 16px;"
        "  font-size: 14px;"
        "}"
        "QPushButton:hover {"
        "  background-color: %4;"
        "}"
        "QPushButton:pressed {"
        "  background-color: %5;"
        "}"
    ).arg(ThemeColors::backgroundAlt(m_darkMode).name(),
          textColor.name(),
          borderColor.name(),
          hoverColor.name(),
          pressedColor.name());
    
    m_newGroupButton->setStyleSheet(buttonStyle);
    m_cancelButton->setStyleSheet(buttonStyle);
    
    // The "Ungrouped only" toggle is a filter, so it reads as highlighted
    // while it is engaged.
    m_ungroupedOnlyButton->setStyleSheet(QString(
        "QPushButton {"
        "  background-color: %1;"
        "  color: %2;"
        "  border: 1px solid %3;"
        "  border-radius: 8px;"
        "  padding: 8px 14px;"
        "  font-size: 13px;"
        "}"
        "QPushButton:hover {"
        "  background-color: %4;"
        "}"
        "QPushButton:checked {"
        "  background-color: %5;"
        "  color: #ffffff;"
        "  border-color: %5;"
        "  font-weight: bold;"
        "}"
    ).arg(ThemeColors::backgroundAlt(m_darkMode).name(),
          textColor.name(),
          borderColor.name(),
          hoverColor.name(),
          accentColor.name()));
    
    // The OK button is the primary action - accent colored.
    m_okButton->setStyleSheet(QString(
        "QPushButton {"
        "  background-color: %1;"
        "  color: #ffffff;"
        "  border: none;"
        "  border-radius: 8px;"
        "  padding: 8px 20px;"
        "  font-size: 14px;"
        "  font-weight: bold;"
        "}"
        "QPushButton:hover {"
        "  background-color: %2;"
        "}"
        "QPushButton:pressed {"
        "  background-color: %2;"
        "}"
    ).arg(accentColor.name(), accentColor.darker(115).name()));
}

QStringList GroupPickerDialog::selectedBundlePaths() const
{
    // QSet::values() has an unspecified order; sort so the stored membership
    // is stable across saves.
    QStringList paths = m_selectedPaths.values();
    paths.sort();
    return paths;
}

void GroupPickerDialog::setDarkMode(bool dark)
{
    if (m_darkMode != dark) {
        m_darkMode = dark;
        applyTheme();
        
        // Repopulate to update the row text colors. populateNotebooks()
        // re-applies the active search text and the Ungrouped-only filter.
        populateNotebooks();
    }
}

QListWidgetItem* GroupPickerDialog::createNotebookRow(const NotebookInfo& info)
{
    NotebookLibrary* lib = NotebookLibrary::instance();
    
    // Look up the notebook's display metadata
    QString displayName = info.displayName();
    QString typeTag;
    bool isStarred = info.isStarred;
    
    if (info.isPdfBased) {
        typeTag = tr("PDF");
    } else if (info.isEdgeless) {
        typeTag = tr("Edgeless");
    } else {
        typeTag = tr("Paged");
    }
    
    // Row text: name on the first line, type/star/groups on the second.
    QStringList details;
    if (!typeTag.isEmpty()) {
        details << typeTag;
    }
    if (isStarred) {
        details << tr("Starred");
    }
    
    // Which groups this notebook already belongs to. A notebook in no group
    // lives in the built-in "Ungrouped" section.
    const QStringList groupNames = [&]() {
        QStringList names;
        for (const NotebookGroup& group : lib->groups()) {
            if (group.bundlePaths.contains(info.bundlePath)) {
                names << group.name;
            }
        }
        if (names.isEmpty()) {
            names << tr("Ungrouped");
        }
        return names;
    }();
    
    if (!groupNames.isEmpty()) {
        details << tr("In: %1").arg(groupNames.join(", "));
    }
    
    const QString firstLine = displayName;
    const QString secondLine = details.join(" · ");
    
    auto* item = new QListWidgetItem();
    item->setData(Qt::UserRole, info.bundlePath);
    item->setData(Qt::UserRole + 1, NotebookItem);
    // Keep the clean text around so the check mark can be toggled without
    // having to parse the displayed string.
    item->setData(Qt::UserRole + 2, firstLine);
    item->setData(Qt::UserRole + 3, secondLine);
    item->setSizeHint(QSize(0, ITEM_HEIGHT));
    
    // Checked notebooks are shown in the accent color, unchecked ones in the
    // regular text color.
    item->setForeground(m_selectedPaths.contains(info.bundlePath)
                            ? ThemeColors::selectionBorder(m_darkMode)
                            : ThemeColors::textPrimary(m_darkMode));
    
    return item;
}

void GroupPickerDialog::updateRowAppearance()
{
    for (int i = 0; i < m_notebookList->count(); ++i) {
        QListWidgetItem* item = m_notebookList->item(i);
        if (item->data(Qt::UserRole + 1).toInt() != NotebookItem) {
            continue;
        }
        
        const QString path = item->data(Qt::UserRole).toString();
        const bool selected = m_selectedPaths.contains(path);
        
        item->setForeground(selected ? ThemeColors::selectionBorder(m_darkMode)
                                     : ThemeColors::textPrimary(m_darkMode));
        
        // Mark checked rows with a leading check mark so the state is
        // obvious without relying on color alone.
        const QString firstLine = item->data(Qt::UserRole + 2).toString();
        const QString secondLine = item->data(Qt::UserRole + 3).toString();
        
        QString text = selected ? QString("✓  ") + firstLine : QString("      ") + firstLine;
        if (!secondLine.isEmpty()) {
            text += "\n" + secondLine;
        }
        item->setText(text);
    }
}

void GroupPickerDialog::populateNotebooks()
{
    NotebookLibrary* lib = NotebookLibrary::instance();
    
    m_notebookList->clear();
    m_visiblePaths.clear();
    m_ungroupedPaths.clear();
    
    // Remember which notebooks are not filed anywhere yet, so the
    // "Ungrouped only" filter can narrow the list to them.
    for (const NotebookInfo& info : lib->ungroupedNotebooks()) {
        m_ungroupedPaths.insert(info.bundlePath);
    }
    
    // Every notebook the library tracks can be a group member.
    const QList<NotebookInfo> notebooks = lib->recentNotebooks();
    if (notebooks.isEmpty()) {
        auto* emptyItem = new QListWidgetItem(tr("No notebooks yet."));
        emptyItem->setData(Qt::UserRole + 1, SectionHeader);
        emptyItem->setFlags(emptyItem->flags() & ~(Qt::ItemIsSelectable | Qt::ItemIsEnabled));
        emptyItem->setForeground(ThemeColors::textSecondary(m_darkMode));
        m_notebookList->addItem(emptyItem);
        return;
    }
    
    for (const NotebookInfo& info : notebooks) {
        m_notebookList->addItem(createNotebookRow(info));
        m_visiblePaths.insert(info.bundlePath);
    }
    
    // Apply the check marks now that the rows exist.
    updateRowAppearance();
    
    // Re-apply the active filters to the fresh rows.
    applyFilters();
}

void GroupPickerDialog::filterNotebooks(const QString& text)
{
    const QString filter = text.trimmed().toLower();
    
    for (int i = 0; i < m_notebookList->count(); ++i) {
        QListWidgetItem* item = m_notebookList->item(i);
        if (item->data(Qt::UserRole + 1).toInt() != NotebookItem) {
            continue;  // Leave headers alone
        }
        
        const QString path = item->data(Qt::UserRole).toString();
        
        // Match against the clean name and the bundle path, not the
        // decorated row text (which carries a check mark prefix).
        const QString firstLine = item->data(Qt::UserRole + 2).toString();
        const bool matchesText = filter.isEmpty()
                                 || firstLine.toLower().contains(filter)
                                 || path.toLower().contains(filter);
        
        // The "Ungrouped only" filter keeps the notebooks that are not
        // filed anywhere yet.
        const bool matchesGroup = !m_ungroupedOnly || m_ungroupedPaths.contains(path);
        
        item->setHidden(!(matchesText && matchesGroup));
    }
}

void GroupPickerDialog::applyFilters()
{
    filterNotebooks(m_searchInput->text());
}

void GroupPickerDialog::onSearchTextChanged(const QString& text)
{
    filterNotebooks(text);
}

void GroupPickerDialog::onUngroupedOnlyToggled(bool checked)
{
    m_ungroupedOnly = checked;
    applyFilters();
}

void GroupPickerDialog::onNotebookClicked(QListWidgetItem* item)
{
    if (!item || item->data(Qt::UserRole + 1).toInt() != NotebookItem) {
        return;
    }
    
    const QString path = item->data(Qt::UserRole).toString();
    if (path.isEmpty()) {
        return;
    }
    
    if (m_selectedPaths.contains(path)) {
        m_selectedPaths.remove(path);
    } else {
        m_selectedPaths.insert(path);
    }
    
    updateRowAppearance();
}

void GroupPickerDialog::onCreateGroupClicked()
{
    bool ok;
    const QString name = QInputDialog::getText(this, tr("New Group"),
                                               tr("Group name:"),
                                               QLineEdit::Normal, QString(), &ok);
    if (!ok || name.trimmed().isEmpty()) {
        return;
    }
    
    const QString groupId = NotebookLibrary::instance()->createGroup(
        name.trimmed(), GroupModel::ungroupedName());
    if (groupId.isEmpty()) {
        // The name was either taken already or reserved for the Ungrouped
        // section - say which, so the user knows what to change.
        const bool reserved = name.trimmed() == GroupModel::ungroupedName();
        QMessageBox::warning(this, tr("New Group"),
                             reserved
                                 ? tr("\"%1\" is reserved for the Ungrouped section. "
                                     "Please choose another name.").arg(name.trimmed())
                                 : tr("A group named \"%1\" already exists.").arg(name.trimmed()));
        return;
    }
    
    // Switch the dialog to the freshly created group and pre-check nothing:
    // the user still has to pick the notebooks.
    m_groupId = groupId;
    m_groupName = name.trimmed();
    m_selectedPaths.clear();
    
    m_titleLabel->setText(tr("Add to \"%1\"").arg(m_groupName));
    populateNotebooks();
}

bool GroupPickerDialog::editGroupMembers(const QString& groupId, QWidget* parent, bool dark)
{
    GroupPickerDialog dialog(groupId, parent, dark);
    
    if (dialog.exec() != QDialog::Accepted) {
        return false;
    }
    
    // The user may have created a new group from inside the dialog, so write
    // the membership to whichever group the dialog ended up on.
    NotebookLibrary::instance()->setGroupMembers(dialog.groupId(), dialog.selectedBundlePaths());
    return true;
}
