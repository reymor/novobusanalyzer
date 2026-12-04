#include "FilterDialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QStringList>
#include <QVBoxLayout>

#include <cstdint>
#include <utility>

FilterDialog::FilterDialog(QWidget* parent) : QDialog(parent) {
  setWindowTitle(tr("Message filter"));

  m_mode = new QComboBox(this);
  m_mode->addItem(tr("Show all messages"));
  m_mode->addItem(tr("Only listed identifiers"));
  m_mode->addItem(tr("Exclude listed identifiers"));

  m_ids = new QLineEdit(this);
  m_ids->setPlaceholderText(tr("0x100, 0x200, 0x18FF50E5x"));

  m_applyToLogging = new QCheckBox(tr("Apply to logging"), this);

  auto* form = new QFormLayout;
  form->addRow(tr("Mode:"), m_mode);
  form->addRow(tr("Identifiers:"), m_ids);
  form->addRow(QString(), m_applyToLogging);

  auto* hint = new QLabel(
      tr("Identifiers are hexadecimal. Append 'x' for a 29-bit identifier; "
         "values above 0x7FF are treated as extended automatically."),
      this);
  hint->setWordWrap(true);

  auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok |
                                           QDialogButtonBox::Cancel,
                                       this);
  connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
  connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

  auto* layout = new QVBoxLayout(this);
  layout->addLayout(form);
  layout->addWidget(hint);
  layout->addWidget(buttons);
}

void FilterDialog::setFilter(const nba::filter::CanFilter& filter,
                             bool applyToLogging) {
  if (!filter.isActive()) {
    m_mode->setCurrentIndex(0);
  } else if (filter.mode() == nba::filter::CanFilter::Mode::Include) {
    m_mode->setCurrentIndex(1);
  } else {
    m_mode->setCurrentIndex(2);
  }

  QStringList identifiers;
  for (const auto& rule : filter.rules()) {
    QString text = QStringLiteral("%1").arg(
        rule.id, rule.extended ? 8 : 3, 16, QLatin1Char('0'));
    text = QStringLiteral("0x") + text.toUpper();
    if (rule.extended) {
      text += QLatin1Char('x');
    }
    identifiers << text;
  }
  m_ids->setText(identifiers.join(QStringLiteral(", ")));
  m_applyToLogging->setChecked(applyToLogging);
}

nba::filter::CanFilter FilterDialog::filter() const {
  nba::filter::CanFilter result;
  const int mode = m_mode->currentIndex();
  if (mode == 0) {
    return result;
  }
  result.setMode(mode == 1 ? nba::filter::CanFilter::Mode::Include
                           : nba::filter::CanFilter::Mode::Exclude);

  QString text = m_ids->text();
  text.replace(QLatin1Char(','), QLatin1Char(' '));
  text.replace(QLatin1Char(';'), QLatin1Char(' '));

  std::vector<nba::filter::CanFilterRule> rules;
  const QStringList tokens =
      text.split(QLatin1Char(' '), Qt::SkipEmptyParts);
  for (QString token : tokens) {
    token = token.trimmed();
    bool extended = token.endsWith(QLatin1Char('x'), Qt::CaseInsensitive);
    if (extended) {
      token.chop(1);
    }
    if (token.startsWith(QStringLiteral("0x"), Qt::CaseInsensitive)) {
      token.remove(0, 2);
    }
    bool ok = false;
    const std::uint32_t id = token.toUInt(&ok, 16);
    if (!ok) {
      continue;
    }
    if (id > 0x7FF) {
      extended = true;
    }
    nba::filter::CanFilterRule rule;
    rule.id = id;
    rule.extended = extended;
    rule.mask = extended ? 0x1FFFFFFFU : 0x7FFU;
    rules.push_back(rule);
  }
  result.setRules(std::move(rules));
  return result;
}

bool FilterDialog::applyToLogging() const {
  return m_applyToLogging->isChecked();
}
