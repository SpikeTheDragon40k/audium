//! `BookListModel`: the books of the library for grid and list views.
//!
//! Bind `databasePath` and `revision` to the `LibraryController`; the model
//! reloads whenever either (or `filter`) changes.

use std::path::Path;
use std::pin::Pin;

use audium_storage::ReadOnly;
use audium_storage::read::{self, BookFilter, BookQuery, BookSummary, Scope, Sort};
use cxx_qt::CxxQtType;
use cxx_qt_lib::{QByteArray, QHash, QHashPair_i32_QByteArray, QModelIndex, QString, QVariant};

use crate::convert::{file_url, qs, qs_opt, string_list};

#[cxx_qt::bridge]
pub mod qobject {
    unsafe extern "C++" {
        include!(<QtCore/QAbstractListModel>);
        type QAbstractListModel;

        include!("cxx-qt-lib/qhash.h");
        type QHash_i32_QByteArray = cxx_qt_lib::QHash<cxx_qt_lib::QHashPair_i32_QByteArray>;
        include!("cxx-qt-lib/qmodelindex.h");
        type QModelIndex = cxx_qt_lib::QModelIndex;
        include!("cxx-qt-lib/qstring.h");
        type QString = cxx_qt_lib::QString;
        include!("cxx-qt-lib/qvariant.h");
        type QVariant = cxx_qt_lib::QVariant;
    }

    extern "RustQt" {
        #[qobject]
        #[qml_element]
        #[base = QAbstractListModel]
        #[qproperty(QString, database_path, cxx_name = "databasePath")]
        #[qproperty(i32, revision)]
        /// 0 all books, 1 needs review, 2 continue listening, 3 recently
        /// added, 4 finished; keeping `sort`: 5 not started, 6 in progress,
        /// 7 finished, 8 rated.
        #[qproperty(i32, filter)]
        /// Free-text search (words prefix-match title, author, narrator, series).
        #[qproperty(QString, search)]
        /// 0 title, 1 author, 2 recently played, 3 recently added, 4 rating.
        #[qproperty(i32, sort)]
        /// 0 library, 1 author, 2 narrator, 3 series, 4 collection, 5 no series;
        /// `scopeId` names the author, narrator, series or collection.
        #[qproperty(i32, scope_kind, cxx_name = "scopeKind")]
        #[qproperty(i64, scope_id, cxx_name = "scopeId")]
        #[qproperty(i32, count, READ, NOTIFY)]
        #[qproperty(QString, error_string, cxx_name = "errorString", READ, NOTIFY)]
        type BookListModel = super::BookListModelRust;
    }

    impl cxx_qt::Initialize for BookListModel {}

    unsafe extern "RustQt" {
        #[inherit]
        #[cxx_name = "beginResetModel"]
        fn begin_reset_model(self: Pin<&mut BookListModel>);

        #[inherit]
        #[cxx_name = "endResetModel"]
        fn end_reset_model(self: Pin<&mut BookListModel>);
    }

    unsafe extern "RustQt" {
        #[cxx_override]
        #[cxx_name = "rowCount"]
        fn row_count(self: &BookListModel, parent: &QModelIndex) -> i32;

        #[cxx_override]
        fn data(self: &BookListModel, index: &QModelIndex, role: i32) -> QVariant;

        #[cxx_override]
        #[cxx_name = "roleNames"]
        fn role_names(self: &BookListModel) -> QHash_i32_QByteArray;

        #[qinvokable]
        fn reload(self: Pin<&mut BookListModel>);
    }
}

#[derive(Default)]
pub struct BookListModelRust {
    database_path: QString,
    revision: i32,
    filter: i32,
    search: QString,
    sort: i32,
    scope_kind: i32,
    scope_id: i64,
    count: i32,
    error_string: QString,
    rows: Vec<BookSummary>,
}

// Qt::UserRole + n
const USER_ROLE: i32 = 0x0100;
const ROLES: &[&str] = &[
    "bookId",
    "title",
    "authors",
    "narrators",
    "series",
    "durationMs",
    "coverUrl",
    "available",
    "confidence",
    "trackCount",
    "needsReview",
    "reviewReasons",
    "positionMs",
    "progress",
    "finished",
    "rating",
];

impl cxx_qt::Initialize for qobject::BookListModel {
    fn initialize(self: Pin<&mut Self>) {
        let mut this = self;
        this.as_mut()
            .on_database_path_changed(|m| m.reload())
            .release();
        this.as_mut().on_revision_changed(|m| m.reload()).release();
        this.as_mut().on_filter_changed(|m| m.reload()).release();
        this.as_mut().on_search_changed(|m| m.reload()).release();
        this.as_mut().on_sort_changed(|m| m.reload()).release();
        this.as_mut()
            .on_scope_kind_changed(|m| m.reload())
            .release();
        this.as_mut().on_scope_id_changed(|m| m.reload()).release();
    }
}

fn series_text(b: &BookSummary) -> Option<String> {
    let name = b.series.as_deref()?;
    Some(match b.series_index.as_deref() {
        Some(i) => format!("{name} #{i}"),
        None => name.to_owned(),
    })
}

impl qobject::BookListModel {
    fn reload(mut self: Pin<&mut Self>) {
        let path = String::from(&self.database_path);
        let filter = match self.filter {
            1 => BookFilter::NeedsReview,
            2 => BookFilter::ContinueListening,
            3 => BookFilter::RecentlyAdded,
            4 => BookFilter::Finished,
            5 => BookFilter::NotStarted,
            6 => BookFilter::InProgress,
            7 => BookFilter::FinishedAny,
            8 => BookFilter::Rated,
            _ => BookFilter::All,
        };
        let result = if path.is_empty() {
            Ok(Vec::new())
        } else {
            let search = String::from(&self.search);
            let sort = match self.sort {
                1 => Sort::Author,
                2 => Sort::RecentlyPlayed,
                3 => Sort::RecentlyAdded,
                4 => Sort::Rating,
                _ => Sort::Title,
            };
            let id = self.scope_id;
            let scope = match self.scope_kind {
                1 => Scope::Author(id),
                2 => Scope::Narrator(id),
                3 => Scope::Series(id),
                4 => Scope::Collection(id),
                5 => Scope::NoSeries,
                _ => Scope::Library,
            };
            let query = BookQuery {
                filter,
                scope,
                search: Some(search.as_str()),
                sort,
            };
            ReadOnly::open(Path::new(&path)).and_then(|db| read::query_list(db.conn(), &query))
        };
        let rows = match result {
            Ok(rows) => {
                set_ro!(self, error_string, error_string_changed, QString::default());
                rows
            }
            Err(e) => {
                tracing::error!(error = %e, "cannot list books");
                set_ro!(self, error_string, error_string_changed, qs(&e.to_string()));
                Vec::new()
            }
        };
        self.as_mut().begin_reset_model();
        let count = i32::try_from(rows.len()).unwrap_or(i32::MAX);
        self.as_mut().rust_mut().rows = rows;
        self.as_mut().end_reset_model();
        set_ro!(self, count, count_changed, count);
    }

    fn row_count(&self, parent: &QModelIndex) -> i32 {
        // The rows themselves, not `count`: views re-read the row count
        // during endResetModel(), before `count` is updated.
        if parent.is_valid() {
            0
        } else {
            i32::try_from(self.rows.len()).unwrap_or(i32::MAX)
        }
    }

    fn data(&self, index: &QModelIndex, role: i32) -> QVariant {
        let Some(b) = usize::try_from(index.row())
            .ok()
            .and_then(|r| self.rows.get(r))
        else {
            return QVariant::default();
        };
        match role - USER_ROLE - 1 {
            0 => QVariant::from(&b.id.0),
            1 => QVariant::from(&qs(&b.title)),
            2 => QVariant::from(&qs(&b.authors.join(", "))),
            3 => QVariant::from(&qs(&b.narrators.join(", "))),
            4 => QVariant::from(&qs_opt(series_text(b).as_deref())),
            5 => QVariant::from(&b.duration_ms),
            6 => QVariant::from(&file_url(b.cover_path.as_deref())),
            7 => QVariant::from(&b.available),
            8 => QVariant::from(&i32::from(b.confidence)),
            9 => QVariant::from(&b.track_count),
            10 => QVariant::from(&!b.review_reasons.is_empty()),
            11 => QVariant::from(&string_list(&b.review_reasons)),
            12 => QVariant::from(&b.position_ms),
            13 => QVariant::from(&if b.finished {
                1.0
            } else if b.duration_ms > 0 {
                (b.position_ms as f64 / b.duration_ms as f64).clamp(0.0, 1.0)
            } else {
                0.0
            }),
            14 => QVariant::from(&b.finished),
            // 0: not rated.
            15 => QVariant::from(&i32::from(b.rating.unwrap_or(0))),
            _ => QVariant::default(),
        }
    }

    fn role_names(&self) -> QHash<QHashPair_i32_QByteArray> {
        let mut roles = QHash::<QHashPair_i32_QByteArray>::default();
        for (i, name) in (1..).zip(ROLES) {
            roles.insert(USER_ROLE + i, QByteArray::from(*name));
        }
        roles
    }
}
