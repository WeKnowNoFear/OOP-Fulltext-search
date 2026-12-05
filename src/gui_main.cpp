#include <algorithm>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <QAbstractItemView>
#include <QApplication>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QListWidgetItem>
#include <QMainWindow>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSplitter>
#include <QStackedWidget>
#include <QStatusBar>
#include <QSize>
#include <QStringList>
#include <QVBoxLayout>
#include <QWidget>

#include "Database.hpp"
#include "Document.hpp"
#include "DocumentCollection.hpp"
#include "Indexer.hpp"
#include "SearchEngine.hpp"
#include "SearchResult.hpp"
#include "Tokenizer.hpp"

namespace
{
    QString toQString(const std::string &value)
    {
        return QString::fromUtf8(value.data(), static_cast<qsizetype>(value.size()));
    }

    class BusyCursor
    {
    public:
        BusyCursor()
        {
            QApplication::setOverrideCursor(Qt::WaitCursor);
            QApplication::processEvents();
        }

        ~BusyCursor()
        {
            if (QApplication::overrideCursor() != nullptr)
            {
                QApplication::restoreOverrideCursor();
            }
        }
    };
}

class SearchWindow final : public QMainWindow
{
public:
    explicit SearchWindow(const std::string &databasePath)
        : databasePath_(databasePath)
    {
        setWindowTitle("FullText — поиск по документам");
        setMinimumSize(1100, 700);
        resize(1450, 900);

        buildInterface();
        applyStyle();

        std::string errorMessage;
        if (!openDatabase(databasePath_, errorMessage))
        {
            QMessageBox::critical(this, "Ошибка базы данных", toQString(errorMessage));
            setStatus("Не удалось открыть базу данных", true);
        }
    }

private:
    Tokenizer tokenizer_;
    Database database_;
    std::unique_ptr<SearchEngine> searchEngine_;

    std::string databasePath_;
    std::vector<Document> documents_;
    std::vector<SearchResult> searchResults_;

    QLabel *databaseNameLabel_ = nullptr;
    QLabel *documentCountLabel_ = nullptr;
    QLabel *resultCountLabel_ = nullptr;
    QLabel *previewTitleLabel_ = nullptr;
    QLabel *previewInfoLabel_ = nullptr;
    QLabel *matchedTermsLabel_ = nullptr;
    QLabel *statusLabel_ = nullptr;

    QLineEdit *queryEdit_ = nullptr;
    QListWidget *collectionList_ = nullptr;
    QListWidget *resultsList_ = nullptr;
    QStackedWidget *resultsStack_ = nullptr;
    QLabel *resultsPlaceholder_ = nullptr;
    QPlainTextEdit *previewText_ = nullptr;

    void buildInterface()
    {
        auto *central = new QWidget(this);
        auto *rootLayout = new QHBoxLayout(central);
        rootLayout->setContentsMargins(0, 0, 0, 0);
        rootLayout->setSpacing(0);

        // Левая панель.
        auto *sidebar = new QFrame(central);
        sidebar->setObjectName("sidebar");
        sidebar->setFixedWidth(285);
        auto *sideLayout = new QVBoxLayout(sidebar);
        sideLayout->setContentsMargins(22, 24, 22, 22);
        sideLayout->setSpacing(12);

        auto *brand = new QLabel("FULLTEXT", sidebar);
        brand->setObjectName("brandLabel");
        auto *brandSubtitle = new QLabel("ПОИСК ПО КОЛЛЕКЦИИ ДОКУМЕНТОВ", sidebar);
        brandSubtitle->setObjectName("brandSubtitle");
        sideLayout->addWidget(brand);
        sideLayout->addWidget(brandSubtitle);
        sideLayout->addSpacing(18);

        auto *databaseCaption = new QLabel("ТЕКУЩАЯ БАЗА ДАННЫХ", sidebar);
        databaseCaption->setObjectName("sideCaption");
        sideLayout->addWidget(databaseCaption);

        auto *databaseCard = new QFrame(sidebar);
        databaseCard->setObjectName("databaseCard");
        auto *databaseCardLayout = new QVBoxLayout(databaseCard);
        databaseCardLayout->setContentsMargins(12, 12, 12, 12);
        databaseCardLayout->setSpacing(5);

        databaseNameLabel_ = new QLabel("Не подключена", databaseCard);
        databaseNameLabel_->setObjectName("databaseName");
        databaseNameLabel_->setWordWrap(true);
        documentCountLabel_ = new QLabel("0 документов", databaseCard);
        documentCountLabel_->setObjectName("databaseMeta");
        databaseCardLayout->addWidget(databaseNameLabel_);
        databaseCardLayout->addWidget(documentCountLabel_);
        sideLayout->addWidget(databaseCard);

        auto *openDatabaseButton = new QPushButton("Открыть базу данных", sidebar);
        openDatabaseButton->setObjectName("sideButton");
        sideLayout->addWidget(openDatabaseButton);

        sideLayout->addSpacing(12);
        auto *managementCaption = new QLabel("УПРАВЛЕНИЕ ИНДЕКСОМ", sidebar);
        managementCaption->setObjectName("sideCaption");
        sideLayout->addWidget(managementCaption);

        auto *addDocumentsButton = new QPushButton("＋  Добавить папку документов", sidebar);
        addDocumentsButton->setObjectName("sidePrimaryButton");
        auto *rebuildButton = new QPushButton("↻  Перестроить индекс", sidebar);
        rebuildButton->setObjectName("sideButton");
        sideLayout->addWidget(addDocumentsButton);
        sideLayout->addWidget(rebuildButton);

        sideLayout->addSpacing(16);
        auto *collectionCaption = new QLabel("ДОКУМЕНТЫ В БАЗЕ", sidebar);
        collectionCaption->setObjectName("sideCaption");
        sideLayout->addWidget(collectionCaption);

        collectionList_ = new QListWidget(sidebar);
        collectionList_->setObjectName("collectionList");
        collectionList_->setSelectionMode(QAbstractItemView::SingleSelection);
        collectionList_->setSpacing(3);
        sideLayout->addWidget(collectionList_, 1);

        auto *sideFootnote = new QLabel("Русский  ·  English\nЛемматизированный поиск", sidebar);
        sideFootnote->setObjectName("sideFootnote");
        sideLayout->addWidget(sideFootnote);

        rootLayout->addWidget(sidebar);

        // Центральная часть.
        auto *mainArea = new QWidget(central);
        auto *mainLayout = new QVBoxLayout(mainArea);
        mainLayout->setContentsMargins(30, 26, 30, 16);
        mainLayout->setSpacing(16);

        auto *header = new QVBoxLayout();
        header->setSpacing(5);
        auto *title = new QLabel("Поиск по документам", mainArea);
        title->setObjectName("pageTitle");
        auto *subtitle = new QLabel(
            "Находите документы на русском и английском языках по словоформам и их начальным формам.",
            mainArea);
        subtitle->setObjectName("pageSubtitle");
        subtitle->setWordWrap(true);
        header->addWidget(title);
        header->addWidget(subtitle);
        mainLayout->addLayout(header);

        auto *searchBar = new QFrame(mainArea);
        searchBar->setObjectName("searchBar");
        auto *searchLayout = new QHBoxLayout(searchBar);
        searchLayout->setContentsMargins(14, 8, 8, 8);
        searchLayout->setSpacing(10);

        queryEdit_ = new QLineEdit(searchBar);
        queryEdit_->setObjectName("queryEdit");
        queryEdit_->setPlaceholderText("Введите запрос, например: базы данных или machine learning...");
        queryEdit_->setClearButtonEnabled(true);
        auto *searchButton = new QPushButton("Найти", searchBar);
        searchButton->setObjectName("searchButton");
        searchButton->setMinimumWidth(112);
        searchLayout->addWidget(queryEdit_, 1);
        searchLayout->addWidget(searchButton);
        mainLayout->addWidget(searchBar);

        auto *resultsHeader = new QHBoxLayout();
        auto *resultsTitle = new QLabel("Результаты поиска", mainArea);
        resultsTitle->setObjectName("sectionTitle");
        resultCountLabel_ = new QLabel("Введите запрос", mainArea);
        resultCountLabel_->setObjectName("mutedLabel");
        resultsHeader->addWidget(resultsTitle);
        resultsHeader->addStretch(1);
        resultsHeader->addWidget(resultCountLabel_);
        mainLayout->addLayout(resultsHeader);

        auto *splitter = new QSplitter(Qt::Horizontal, mainArea);
        splitter->setObjectName("contentSplitter");
        splitter->setChildrenCollapsible(false);

        // Список результатов.
        auto *resultsPanel = new QFrame(splitter);
        resultsPanel->setObjectName("panel");
        auto *resultsPanelLayout = new QVBoxLayout(resultsPanel);
        resultsPanelLayout->setContentsMargins(12, 12, 12, 12);

        resultsStack_ = new QStackedWidget(resultsPanel);
        resultsList_ = new QListWidget(resultsStack_);
        resultsList_->setObjectName("resultsList");
        resultsList_->setSelectionMode(QAbstractItemView::SingleSelection);
        resultsList_->setSpacing(7);
        resultsList_->setWordWrap(true);

        resultsPlaceholder_ = new QLabel(
            "Введите поисковый запрос, чтобы увидеть\nподходящие документы.",
            resultsStack_);
        resultsPlaceholder_->setObjectName("placeholderLabel");
        resultsPlaceholder_->setAlignment(Qt::AlignCenter);
        resultsPlaceholder_->setWordWrap(true);

        resultsStack_->addWidget(resultsList_);
        resultsStack_->addWidget(resultsPlaceholder_);
        resultsStack_->setCurrentWidget(resultsPlaceholder_);
        resultsPanelLayout->addWidget(resultsStack_);

        // Панель просмотра документа.
        auto *previewPanel = new QFrame(splitter);
        previewPanel->setObjectName("panel");
        auto *previewLayout = new QVBoxLayout(previewPanel);
        previewLayout->setContentsMargins(20, 18, 20, 18);
        previewLayout->setSpacing(10);

        auto *previewCaption = new QLabel("ПРОСМОТР ДОКУМЕНТА", previewPanel);
        previewCaption->setObjectName("sideCaptionLight");
        previewTitleLabel_ = new QLabel("Документ не выбран", previewPanel);
        previewTitleLabel_->setObjectName("previewTitle");
        previewTitleLabel_->setWordWrap(true);
        previewInfoLabel_ = new QLabel("Выберите результат поиска или документ из коллекции.", previewPanel);
        previewInfoLabel_->setObjectName("mutedLabel");
        previewInfoLabel_->setWordWrap(true);
        matchedTermsLabel_ = new QLabel("", previewPanel);
        matchedTermsLabel_->setObjectName("matchedTerms");
        matchedTermsLabel_->setWordWrap(true);

        previewText_ = new QPlainTextEdit(previewPanel);
        previewText_->setObjectName("previewText");
        previewText_->setReadOnly(true);
        previewText_->setPlaceholderText("Здесь появится содержимое выбранного документа.");
        previewText_->setLineWrapMode(QPlainTextEdit::WidgetWidth);

        previewLayout->addWidget(previewCaption);
        previewLayout->addWidget(previewTitleLabel_);
        previewLayout->addWidget(previewInfoLabel_);
        previewLayout->addWidget(matchedTermsLabel_);
        previewLayout->addWidget(previewText_, 1);

        splitter->addWidget(resultsPanel);
        splitter->addWidget(previewPanel);
        splitter->setStretchFactor(0, 5);
        splitter->setStretchFactor(1, 6);
        splitter->setSizes({480, 620});
        mainLayout->addWidget(splitter, 1);

        statusLabel_ = new QLabel("Готово", mainArea);
        statusLabel_->setObjectName("statusLabel");
        mainLayout->addWidget(statusLabel_);

        rootLayout->addWidget(mainArea, 1);
        setCentralWidget(central);

        connect(searchButton, &QPushButton::clicked, this, [this]()
                { performSearch(); });
        connect(queryEdit_, &QLineEdit::returnPressed, this, [this]()
                { performSearch(); });
        connect(openDatabaseButton, &QPushButton::clicked, this, [this]()
                { chooseDatabase(); });
        connect(addDocumentsButton, &QPushButton::clicked, this, [this]()
                { addDocuments(); });
        connect(rebuildButton, &QPushButton::clicked, this, [this]()
                { rebuildIndex(); });
        connect(resultsList_, &QListWidget::currentRowChanged, this, [this](int row)
                { showSearchResult(row); });
        connect(collectionList_, &QListWidget::currentRowChanged, this, [this](int row)
                { showCollectionDocument(row); });
    }

    void applyStyle()
    {
        setStyleSheet(R"STYLE(
            QMainWindow, QWidget {
                font-family: "Inter", "Noto Sans", "Ubuntu", sans-serif;
                font-size: 13px;
                color: #202b3c;
            }
            QMainWindow { background: #f3f5fa; }
            QFrame#sidebar { background: #172338; border: none; }
            QLabel#brandLabel { color: #ffffff; font-size: 25px; font-weight: 800; letter-spacing: 2px; }
            QLabel#brandSubtitle { color: #92a2bd; font-size: 9px; font-weight: 700; letter-spacing: 1px; }
            QLabel#sideCaption { color: #8292ad; font-size: 10px; font-weight: 800; letter-spacing: 1px; }
            QLabel#sideCaptionLight { color: #8996aa; font-size: 10px; font-weight: 800; letter-spacing: 1px; }
            QFrame#databaseCard { background: #22314a; border: 1px solid #31415c; border-radius: 10px; }
            QLabel#databaseName { color: #f3f6fc; font-size: 13px; font-weight: 700; }
            QLabel#databaseMeta { color: #9aabc5; font-size: 11px; }
            QPushButton#sideButton, QPushButton#sidePrimaryButton {
                min-height: 40px; border-radius: 8px; padding: 0 10px;
                text-align: left; font-weight: 600;
            }
            QPushButton#sideButton { background: #263650; color: #e7edf7; border: 1px solid #344663; }
            QPushButton#sideButton:hover { background: #304361; }
            QPushButton#sidePrimaryButton { background: #5278e8; color: white; border: 1px solid #6386f0; }
            QPushButton#sidePrimaryButton:hover { background: #6287f4; }
            QListWidget#collectionList { background: transparent; color: #dce4f1; border: none; outline: none; }
            QListWidget#collectionList::item { padding: 8px 9px; border-radius: 6px; margin: 1px 0; }
            QListWidget#collectionList::item:hover { background: #263650; }
            QListWidget#collectionList::item:selected { background: #344b70; color: white; }
            QLabel#sideFootnote { color: #8191ab; font-size: 10px; }
            QLabel#pageTitle { color: #1e2b40; font-size: 27px; font-weight: 800; }
            QLabel#pageSubtitle { color: #778398; font-size: 12px; }
            QFrame#searchBar { background: white; border: 1px solid #dfe5ef; border-radius: 11px; }
            QLineEdit#queryEdit { border: none; background: transparent; color: #253148; padding: 8px 4px; font-size: 14px; selection-background-color: #b9c9ff; }
            QPushButton#searchButton { background: #4268dc; color: white; border: none; border-radius: 8px; padding: 10px 18px; font-weight: 700; }
            QPushButton#searchButton:hover { background: #5278ea; }
            QLabel#sectionTitle { color: #253148; font-size: 16px; font-weight: 800; }
            QLabel#mutedLabel { color: #8590a2; font-size: 11px; }
            QFrame#panel { background: #ffffff; border: 1px solid #e3e8f0; border-radius: 12px; }
            QSplitter::handle { background: transparent; width: 10px; }
            QListWidget#resultsList { background: transparent; border: none; outline: none; }
            QListWidget#resultsList::item { background: #ffffff; color: #26344b; border: 1px solid #e6eaf1; border-radius: 9px; padding: 13px; margin: 2px 1px; }
            QListWidget#resultsList::item:hover { background: #f7f9ff; border: 1px solid #cbd6f4; }
            QListWidget#resultsList::item:selected { background: #eef2ff; border: 1px solid #91a8f0; color: #203b88; }
            QLabel#placeholderLabel { color: #9aa4b4; font-size: 13px; }
            QLabel#previewTitle { color: #243149; font-size: 18px; font-weight: 800; }
            QLabel#matchedTerms { color: #4d67ad; background: #f0f3ff; border-radius: 7px; padding: 8px; font-size: 11px; }
            QPlainTextEdit#previewText { background: #fafbfe; color: #354258; border: 1px solid #edf0f5; border-radius: 8px; padding: 12px; font-size: 12px; selection-background-color: #c8d5ff; }
            QLabel#statusLabel { color: #8590a2; font-size: 10px; padding-left: 2px; }
            QScrollBar:vertical { background: transparent; width: 9px; margin: 3px; }
            QScrollBar::handle:vertical { background: #cbd3df; border-radius: 4px; min-height: 25px; }
            QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }
        )STYLE");
    }

    bool openDatabase(const std::string &path, std::string &errorMessage)
    {
        searchEngine_.reset();
        database_.close();

        if (!database_.open(path, errorMessage))
        {
            databaseNameLabel_->setText("Не подключена");
            return false;
        }

        if (!database_.initialize(errorMessage))
        {
            database_.close();
            databaseNameLabel_->setText("Не подключена");
            return false;
        }

        databasePath_ = path;
        searchEngine_ = std::make_unique<SearchEngine>(tokenizer_, database_);
        databaseNameLabel_->setText(QFileInfo(toQString(path)).fileName());
        databaseNameLabel_->setToolTip(toQString(path));
        clearSearchResults();

        return refreshCollection(errorMessage);
    }

    bool refreshCollection(std::string &errorMessage)
    {
        DocumentCollection collection;
        if (!database_.loadDocuments(collection, errorMessage))
        {
            return false;
        }

        documents_ = collection.getDocuments();
        collectionList_->clear();
        for (const Document &document : documents_)
        {
            auto *item = new QListWidgetItem(toQString(document.getTitle()));
            item->setToolTip(toQString(document.getTitle()));
            collectionList_->addItem(item);
        }

        documentCountLabel_->setText(
            QString("%1 документов в коллекции").arg(static_cast<qulonglong>(documents_.size())));
        return true;
    }

    void chooseDatabase()
    {
        const QString selectedPath = QFileDialog::getOpenFileName(
            this,
            "Открыть базу данных",
            toQString(databasePath_),
            "Базы SQLite (*.db *.sqlite);;Все файлы (*)");

        if (selectedPath.isEmpty())
        {
            return;
        }

        std::string errorMessage;
        if (!openDatabase(selectedPath.toUtf8().toStdString(), errorMessage))
        {
            QMessageBox::critical(this, "Ошибка базы данных", toQString(errorMessage));
            setStatus("Ошибка открытия базы данных", true);
            return;
        }

        setStatus("База данных открыта");
    }

    void performSearch()
    {
        if (!searchEngine_)
        {
            QMessageBox::warning(this, "Нет базы данных", "Сначала откройте базу данных.");
            return;
        }

        const QString query = queryEdit_->text().trimmed();
        if (query.isEmpty())
        {
            queryEdit_->setFocus();
            return;
        }

        std::vector<SearchResult> found;
        std::string errorMessage;
        bool success = false;
        {
            BusyCursor busy;
            success = searchEngine_->search(query.toUtf8().toStdString(), found, errorMessage);
        }

        if (!success)
        {
            QMessageBox::critical(this, "Ошибка поиска", toQString(errorMessage));
            setStatus("Не удалось выполнить поиск", true);
            return;
        }

        searchResults_ = std::move(found);
        resultsList_->clear();
        previewText_->clear();
        previewTitleLabel_->setText("Документ не выбран");
        previewInfoLabel_->setText("Выберите результат, чтобы открыть его содержимое.");
        matchedTermsLabel_->clear();

        if (searchResults_.empty())
        {
            resultsCountText("Ничего не найдено");
            resultsPlaceholder_->setText("По этому запросу документы не найдены.\nПопробуйте изменить формулировку.");
            resultsStack_->setCurrentWidget(resultsPlaceholder_);
            setStatus(QString("По запросу «%1» совпадений нет").arg(query));
            return;
        }

        for (const SearchResult &result : searchResults_)
        {
            const QString title = toQString(result.title);
            const QString details = QString("Релевантность: %1%   ·   %2 слов   ·   ID %3")
                                        .arg(result.relevanceScore * 100.0, 0, 'f', 2)
                                        .arg(static_cast<qulonglong>(result.documentLength))
                                        .arg(static_cast<qulonglong>(result.documentId));
            auto *item = new QListWidgetItem(title + "\n" + details);
            item->setSizeHint(QSize(0, 72));
            resultsList_->addItem(item);
        }

        resultsCountText(QString("Найдено: %1").arg(static_cast<qulonglong>(searchResults_.size())));
        resultsStack_->setCurrentWidget(resultsList_);
        resultsList_->setCurrentRow(0);
        setStatus(QString("Поиск завершён: найдено документов — %1")
                      .arg(static_cast<qulonglong>(searchResults_.size())));
    }

    void resultsCountText(const QString &text)
    {
        resultCountLabel_->setText(text);
    }

    void showSearchResult(int row)
    {
        if (row < 0 || static_cast<std::size_t>(row) >= searchResults_.size())
        {
            return;
        }

        const SearchResult &result = searchResults_[static_cast<std::size_t>(row)];
        previewTitleLabel_->setText(toQString(result.title));
        previewInfoLabel_->setText(
            QString("Документ ID %1  ·  %2 слов  ·  Релевантность %3%")
                .arg(static_cast<qulonglong>(result.documentId))
                .arg(static_cast<qulonglong>(result.documentLength))
                .arg(result.relevanceScore * 100.0, 0, 'f', 2));

        std::vector<std::pair<std::string, std::size_t>> matchedTerms(
            result.termFrequencies.begin(), result.termFrequencies.end());
        std::sort(matchedTerms.begin(), matchedTerms.end());

        QStringList termDescriptions;
        for (const auto &entry : matchedTerms)
        {
            termDescriptions.push_back(
                QString("%1 × %2").arg(toQString(entry.first)).arg(static_cast<qulonglong>(entry.second)));
        }
        matchedTermsLabel_->setText("Совпавшие леммы: " + termDescriptions.join(", "));
        previewText_->setPlainText(toQString(result.content));
    }

    void showCollectionDocument(int row)
    {
        if (row < 0 || static_cast<std::size_t>(row) >= documents_.size())
        {
            return;
        }

        const Document &document = documents_[static_cast<std::size_t>(row)];
        previewTitleLabel_->setText(toQString(document.getTitle()));
        previewInfoLabel_->setText(
            QString("Документ коллекции  ·  позиция %1")
                .arg(static_cast<qulonglong>(row + 1)));
        matchedTermsLabel_->setText("Исходный текст документа из базы данных");
        previewText_->setPlainText(toQString(document.getContent()));
    }

    void addDocuments()
    {
        if (!database_.isOpen())
        {
            QMessageBox::warning(this, "Нет базы данных", "Сначала откройте базу данных.");
            return;
        }

        const QString directory = QFileDialog::getExistingDirectory(
            this,
            "Выберите папку с TXT-документами",
            QDir::current().filePath("data"),
            QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);

        if (directory.isEmpty())
        {
            return;
        }

        std::string errorMessage;
        std::size_t addedCount = 0;
        bool success = false;
        {
            BusyCursor busy;
            DocumentCollection collection;
            success = database_.loadDocuments(collection, errorMessage);

            if (success)
            {
                success = collection.appendFromDirectory(
                    directory.toUtf8().toStdString(), addedCount, errorMessage);
            }

            if (success && addedCount > 0)
            {
                Indexer indexer;
                success = indexer.build(collection, tokenizer_, errorMessage);
                if (success)
                {
                    success = database_.save(collection, indexer, errorMessage);
                }
            }
        }

        if (!success)
        {
            QMessageBox::critical(this, "Ошибка добавления документов", toQString(errorMessage));
            setStatus("Добавление документов завершилось ошибкой", true);
            return;
        }

        if (addedCount == 0)
        {
            QMessageBox::information(
                this,
                "Новые документы не найдены",
                "В выбранной папке нет новых TXT-документов. База данных не изменена.");
            setStatus("Новых документов не найдено");
            return;
        }

        if (!refreshCollection(errorMessage))
        {
            QMessageBox::critical(this, "Ошибка обновления", toQString(errorMessage));
            return;
        }

        clearSearchResults();
        QMessageBox::information(
            this,
            "Документы добавлены",
            QString("Добавлено документов: %1\nИндекс обновлён для всей коллекции.")
                .arg(static_cast<qulonglong>(addedCount)));
        setStatus(QString("Добавлено документов: %1. Индекс перестроен.")
                      .arg(static_cast<qulonglong>(addedCount)));
    }

    void rebuildIndex()
    {
        if (!database_.isOpen())
        {
            QMessageBox::warning(this, "Нет базы данных", "Сначала откройте базу данных.");
            return;
        }

        std::string errorMessage;
        bool success = false;
        std::size_t documentCount = 0;
        {
            BusyCursor busy;
            DocumentCollection collection;
            success = database_.loadDocuments(collection, errorMessage);
            documentCount = collection.size();

            if (success && !collection.empty())
            {
                Indexer indexer;
                success = indexer.build(collection, tokenizer_, errorMessage);
                if (success)
                {
                    success = database_.save(collection, indexer, errorMessage);
                }
            }
        }

        if (!success)
        {
            QMessageBox::critical(this, "Ошибка перестройки индекса", toQString(errorMessage));
            setStatus("Перестройка индекса завершилась ошибкой", true);
            return;
        }

        if (documentCount == 0)
        {
            QMessageBox::information(this, "Пустая коллекция", "В базе данных пока нет документов.");
            return;
        }

        if (!refreshCollection(errorMessage))
        {
            QMessageBox::critical(this, "Ошибка обновления", toQString(errorMessage));
            return;
        }

        clearSearchResults();
        QMessageBox::information(
            this,
            "Индекс перестроен",
            QString("Индекс успешно перестроен.\nДокументов: %1")
                .arg(static_cast<qulonglong>(documentCount)));
        setStatus("Индекс успешно перестроен");
    }

    void clearSearchResults()
    {
        searchResults_.clear();
        resultsList_->clear();
        resultsStack_->setCurrentWidget(resultsPlaceholder_);
        resultsPlaceholder_->setText("Введите поисковый запрос, чтобы увидеть\nподходящие документы.");
        resultCountLabel_->setText("Введите запрос");
        previewTitleLabel_->setText("Документ не выбран");
        previewInfoLabel_->setText("Выберите результат поиска или документ из коллекции.");
        matchedTermsLabel_->clear();
        previewText_->clear();
    }

    void setStatus(const QString &message, bool isError = false)
    {
        statusLabel_->setText(message);
        statusLabel_->setStyleSheet(isError ? "color: #c44c55;" : "color: #8590a2;");
        statusBar()->showMessage(message, 5000);
    }
};

int main(int argc, char *argv[])
{
    QApplication application(argc, argv);
    QApplication::setApplicationName("FullText Search");
    QApplication::setOrganizationName("FullText");
    QApplication::setStyle("Fusion");

    const std::string databasePath = argc > 1 ? argv[1] : "search.db";

    SearchWindow window(databasePath);
    window.show();

    return application.exec();
}
