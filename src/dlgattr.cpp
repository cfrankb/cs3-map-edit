#include "dlgattr.h"
#include "ui_dlgattr.h"
#include <QPushButton>
#include <QToolButton>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include "attr.h"
#include "bossdata.h"

// Single source of truth for what each attribute byte means: both the
// sWhatIsThis hint (attrDescription) and the legend table shown by the
// "Legend" button (attrLegendHtml) render from g_attrRows.
//
// MAINTENANCE NOTES (for the next agent):
// - Source of truth for the meanings is the "Attributes" and "bosses"
//   tables in map-edit.md. If that table changes, update g_attrRows here
//   (one row per range/id).
// - Never hardcode hex literals in the rows: values come from
//   src/runtime/attr.h (ATTR_*/PASSAGE_*/SECRET_*) and
//   src/runtime/bossdata.h (BOSS_*). Add a constant there first.
// - Rows are matched top to bottom, first match wins: put specific ids
//   (e.g. BOSS_*) before the broader range they fall in (ATTR_BOSS_*).
// - No .ui edits are needed to add a row: the legend is a QTextBrowser, so
//   rows beyond its capped height (220px in dlgattr.ui) just scroll.
struct AttrRow
{
    int lo;
    int hi;
    const char *what;
};

static const AttrRow g_attrRows[] = {
    { 0x00, 0x00, "do nothing" },
    { PASSAGE_REG_MIN, PASSAGE_REG_MAX, "passages" },
    { SECRET_ATTR_MIN, SECRET_ATTR_MAX, "secret" },
    { ATTR_AUTO_MIN, ATTR_AUTO_MAX, "auto" },
    { BOSS_MR_DEMON, BOSS_MR_DEMON, "boss spawn point: Mr. Demon" },
    { BOSS_GHOST, BOSS_GHOST, "boss spawn point: Ghost" },
    { BOSS_HARPY, BOSS_HARPY, "boss spawn point: Harpy" },
    { BOSS_BEHOLDER, BOSS_BEHOLDER, "boss spawn point: Beholder" },
    { BOSS_ARACHINE, BOSS_ARACHINE, "boss spawn point: Arachine" },
    { ATTR_BOSS_MIN, ATTR_BOSS_MAX, "boss spawn point" },
    { ATTR_RESPAWN_MIN, ATTR_RESPAWN_MAX, "respawn" },
    { ATTR_CRUSHERV_MIN, ATTR_CRUSHERV_MAX, "crusher vertical" },
    { ATTR_CRUSHERH_MIN, ATTR_CRUSHERH_MAX, "crusher horizontal" },
    { ATTR_IDLE_MIN, ATTR_IDLE_MAX, "idle until contact" },
    { ATTR_FREEZE_TRAP, ATTR_FREEZE_TRAP, "freeze trap" },
    { ATTR_TRAP, ATTR_TRAP, "trap" },
    { ATTR_POISON_TRAP, ATTR_POISON_TRAP, "poison trap" },
    { ATTR_MSG_MIN, ATTR_MSG_MAX, "messages" },
};

static QString attrDescription(int a)
{
    for (const AttrRow &r : g_attrRows)
        if (a >= r.lo && a <= r.hi)
            return r.what;
    return "undefined";
}

static QString attrLegendHtml()
{
    QString html = "<table cellspacing='0' cellpadding='2'>";
    for (const AttrRow &r : g_attrRows)
        html += QString("<tr><td><tt>%1%2</tt></td><td>%3</td></tr>")
                    .arg(r.lo, 2, 16, QChar('0'))
                    .arg(r.hi == r.lo ? QString()
                                      : QString("-%1").arg(r.hi, 2, 16, QChar('0')))
                    .arg(r.what);
    return html + "</table>";
}

CDlgAttr::CDlgAttr(QWidget *parent) :
    QDialog(parent),
    ui(new Ui::CDlgAttr)
{
    ui->setupUi(this);
    ui->line_AttrEdit->setFocus();
    setFixedSize(size());
    // Limit to 2 characters
    ui->line_AttrEdit->setMaxLength(2);

    // set a fixed width so the box looks sized for 2 chars
    ui->line_AttrEdit->setFixedWidth(40);

    // align text left
    ui->line_AttrEdit->setAlignment(Qt::AlignLeft);

    // add line validator
    ui->line_AttrEdit->setValidator(
        new QRegularExpressionValidator(QRegularExpression("[\\da-fA-F]{0,2}"),
                                        ui->line_AttrEdit));

    // attribute legend: toggling the button shows/hides the table and
    // resizes the dialog (dialog has no layout, so heights are geometric)
    ui->attrLegend->setHtml(attrLegendHtml()); // QTextBrowser: read-only + scrollable
    ui->attrLegend->hide();
    const int collapsedHeight = height();
    connect(ui->btnLegend, &QToolButton::toggled, this, [this, collapsedHeight](bool on) {
        ui->attrLegend->setVisible(on);
        setFixedSize(width(), on ? ui->attrLegend->geometry().bottom() + 12
                                 : collapsedHeight);
    });
}

CDlgAttr::~CDlgAttr()
{
    delete ui;
}

uint8_t CDlgAttr::attr()
{
    return ui->line_AttrEdit->text().toUInt(nullptr, 16);
}

void CDlgAttr::attr(const uint8_t & a)
{
    ui->line_AttrEdit->setText(QString("%1").arg(a,2,16,QChar('0')));
}

void CDlgAttr::on_line_AttrEdit_textChanged(const QString & text)
{
    bool ok;
    int attr = text.toUInt(&ok, 16);
    static QRegularExpression re("^[\\da-fA-F]{1,2}$");
    auto result = re.match(text, 0, QRegularExpression::NormalMatch, QRegularExpression::NoMatchOption);
    bool valid = ok && attr >= 0 && attr <= 255 && result.hasMatch();
    ui->buttonBox->button(QDialogButtonBox::Ok)->setDisabled(!valid);

    ui->sWhatIsThis->setText(valid ? attrDescription(attr) : "");
}
