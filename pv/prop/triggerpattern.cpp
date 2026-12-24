/* See triggerpattern.hpp for why this is a local fork and not a patch. */

#include <cassert>

#include <QCheckBox>
#include <QComboBox>
#include <QDebug>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QVBoxLayout>

#include <libsigrokcxx/libsigrokcxx.hpp>

#include "triggerpattern.hpp"

using Glib::ustring;

namespace pv {
namespace prop {

namespace {

/* The LA5034's channel map: pod A on even bits, pod B on odd. */
QStringList channel_names()
{
	QStringList l;
	l << "ACLK" << "BCLK";
	for (int i = 0; i < 16; i++)
		l << QString("A%1").arg(i) << QString("B%1").arg(i);
	return l;
}

/*
 * One term's widgets. The device has TWO trigger banks and fits one term in
 * each, so the dialog offers exactly two - that budget is the hardware's,
 * not a simplification.
 */
struct TermUi
{
	QGroupBox *box;
	QComboBox *type;        /* Edge / Value / Range / Duration     */
	QComboBox *chan;        /* editable: a channel or a group      */
	QComboBox *slope;       /* Edge                                */
	QLineEdit *value;       /* Value, Duration                     */
	QLineEdit *vmin;        /* Range                               */
	QLineEdit *vmax;        /* Range                               */
	QComboBox *mode;        /* Range: in / out / min / max         */
	QLineEdit *samples;     /* Duration                            */
	QLabel *l_chan, *l_slope, *l_value, *l_vmin, *l_vmax, *l_mode, *l_samples;

	/*
	 * Emit the '-' / whitespace forms, not ':'.  The driver accepts both,
	 * but sigrok-cli splits its -c options on ':' with no escape, so a
	 * colon spec copied out of this dialog into a command line fails with
	 * "Unknown device option".  Emitting the portable form makes what the
	 * dialog shows paste straight into sigrok-cli.
	 */
	QString spec() const
	{
		const QString g = chan->currentText().trimmed();
		if (g.isEmpty())
			return QString();
		switch (type->currentIndex()) {
		case 0:
			return QString("%1=%2").arg(g, slope->currentText().left(1).toLower());
		case 1:
			return QString("%1=%2").arg(g, value->text().trimmed());
		case 2: {
			QString s = QString("range %1=%2..%3").arg(g,
				vmin->text().trimmed(), vmax->text().trimmed());
			if (mode->currentIndex() != 0)
				s += "-" + mode->currentText();
			return s;
		}
		case 3:
			return QString("dur %1=%2,>=%3").arg(g,
				value->text().trimmed(), samples->text().trimmed());
		}
		return QString();
	}

	void retune()
	{
		const int t = type->currentIndex();
		const bool edge = (t == 0), val = (t == 1), rng = (t == 2), dur = (t == 3);
		slope->setVisible(edge);    l_slope->setVisible(edge);
		value->setVisible(val || dur); l_value->setVisible(val || dur);
		vmin->setVisible(rng);      l_vmin->setVisible(rng);
		vmax->setVisible(rng);      l_vmax->setVisible(rng);
		mode->setVisible(rng);      l_mode->setVisible(rng);
		samples->setVisible(dur);   l_samples->setVisible(dur);
		l_chan->setText(edge ? QObject::tr("Channel") : QObject::tr("Channel / group"));
	}
};

void build_term(TermUi &u, const QString &title, QWidget *parent)
{
	u.box = new QGroupBox(title, parent);
	QFormLayout *f = new QFormLayout(u.box);

	u.type = new QComboBox();
	u.type->addItems({QObject::tr("Edge"), QObject::tr("Value"),
			  QObject::tr("Range"), QObject::tr("Duration")});
	f->addRow(QObject::tr("Type"), u.type);

	u.chan = new QComboBox();
	u.chan->setEditable(true);
	u.chan->addItems(channel_names());
	u.chan->insertSeparator(u.chan->count());
	/* Groups the grammar accepts, as ready-made examples. */
	u.chan->addItems({"A7-A0", "B7-B0", "A15-A0", "A3+A4"});
	u.l_chan = new QLabel(QObject::tr("Channel"));
	f->addRow(u.l_chan, u.chan);

	u.slope = new QComboBox();
	u.slope->addItems({QObject::tr("rising"), QObject::tr("falling"),
			   QObject::tr("either")});
	u.l_slope = new QLabel(QObject::tr("Slope"));
	f->addRow(u.l_slope, u.slope);

	u.value = new QLineEdit("0x00");
	u.l_value = new QLabel(QObject::tr("Value"));
	f->addRow(u.l_value, u.value);

	u.vmin = new QLineEdit("0x00");
	u.l_vmin = new QLabel(QObject::tr("Minimum"));
	f->addRow(u.l_vmin, u.vmin);

	u.vmax = new QLineEdit("0xFF");
	u.l_vmax = new QLabel(QObject::tr("Maximum"));
	f->addRow(u.l_vmax, u.vmax);

	u.mode = new QComboBox();
	u.mode->addItems({"in", "out", "min", "max"});
	u.l_mode = new QLabel(QObject::tr("Range mode"));
	f->addRow(u.l_mode, u.mode);

	u.samples = new QLineEdit("500");
	u.l_samples = new QLabel(QObject::tr("Held for >= samples"));
	f->addRow(u.l_samples, u.samples);
}

}  // anonymous namespace

TriggerPattern::TriggerPattern(QString name, QString desc,
	Getter getter, Setter setter) :
	Property(name, desc, getter, setter),
	widget_(nullptr), line_edit_(nullptr), build_button_(nullptr)
{
}

QWidget* TriggerPattern::get_widget(QWidget *parent, bool auto_commit)
{
	if (widget_)
		return widget_;
	if (!getter_)
		return nullptr;

	try {
		Glib::VariantBase variant = getter_();
		if (!variant.gobj())
			return nullptr;
	} catch (const sigrok::Error &e) {
		qWarning() << tr("Querying config key %1 resulted in %2").arg(name_, e.what());
		return nullptr;
	}

	widget_ = new QWidget(parent);
	QHBoxLayout *h = new QHBoxLayout(widget_);
	h->setContentsMargins(0, 0, 0, 0);

	line_edit_ = new QLineEdit(widget_);
	line_edit_->setMinimumWidth(220);
	line_edit_->setToolTip(tr(
		"Trigger specification. Type it, or press ... to build one.\n"
		"  A5=r                      rising edge\n"
		"  A7:A0=0x3C                bus value\n"
		"  range:A7:A0=0x10..0x60    value in a window\n"
		"  dur:A3+A4=0b11,>=500      held for N samples\n"
		"  A5=r & B3=f               two terms (& or |)"));
	h->addWidget(line_edit_);

	build_button_ = new QPushButton(tr("..."), widget_);
	build_button_->setMaximumWidth(32);
	build_button_->setToolTip(tr("Build a trigger specification"));
	h->addWidget(build_button_);

	update_widget();

	connect(build_button_, SIGNAL(clicked()), this, SLOT(on_build_clicked()));
	if (auto_commit)
		connect(line_edit_, SIGNAL(textEdited(const QString&)),
			this, SLOT(on_text_edited(const QString&)));

	return widget_;
}

void TriggerPattern::update_widget()
{
	if (!line_edit_)
		return;

	Glib::VariantBase variant;
	try {
		variant = getter_();
	} catch (const sigrok::Error &e) {
		qWarning() << tr("Querying config key %1 resulted in %2").arg(name_, e.what());
		return;
	}
	assert(variant.gobj());
	std::string value =
		Glib::VariantBase::cast_dynamic<Glib::Variant<ustring>>(variant).get();
	line_edit_->setText(QString::fromStdString(value));
}

void TriggerPattern::commit()
{
	assert(setter_);
	if (!line_edit_)
		return;

	QByteArray ba = line_edit_->text().toLocal8Bit();

	/* The driver validates and is entitled to refuse. See the same guard in
	 * prop/string.cpp: without it a rejected keystroke terminates PulseView. */
	try {
		setter_(Glib::Variant<ustring>::create(ba.data()));
		line_edit_->setToolTip(line_edit_->toolTip());
	} catch (const sigrok::Error &e) {
		qWarning() << tr("Setting config key %1 to \"%2\" resulted in %3")
			.arg(name_, line_edit_->text(), e.what());
	}
}

void TriggerPattern::on_text_edited(const QString&)
{
	commit();
}

void TriggerPattern::on_build_clicked()
{
	QDialog dlg(widget_);
	dlg.setWindowTitle(tr("Build a trigger"));
	QVBoxLayout *v = new QVBoxLayout(&dlg);

	TermUi t1, t2;
	build_term(t1, tr("Term 1  (trigger bank A)"), &dlg);
	v->addWidget(t1.box);

	QHBoxLayout *ch = new QHBoxLayout();
	QCheckBox *second = new QCheckBox(tr("Second term"), &dlg);
	QComboBox *combine = new QComboBox(&dlg);
	combine->addItems({tr("AND"), tr("OR")});
	ch->addWidget(second);
	ch->addWidget(combine);
	ch->addStretch();
	v->addLayout(ch);

	build_term(t2, tr("Term 2  (trigger bank B)"), &dlg);
	v->addWidget(t2.box);

	QLabel *preview = new QLabel(&dlg);
	preview->setTextInteractionFlags(Qt::TextSelectableByMouse);
	preview->setStyleSheet("QLabel { font-family: monospace; }");
	v->addWidget(new QLabel(tr("Specification:"), &dlg));
	v->addWidget(preview);

	QLabel *note = new QLabel(tr(
		"The device has two trigger banks and fits one term in each, so "
		"two terms is the hardware maximum.\nAn either-edge term uses "
		"both banks and cannot be combined."), &dlg);
	note->setWordWrap(true);
	v->addWidget(note);

	QDialogButtonBox *bb = new QDialogButtonBox(
		QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
	v->addWidget(bb);
	connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
	connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

	auto refresh = [&]() {
		t1.retune();
		t2.retune();
		const bool two = second->isChecked();
		t2.box->setEnabled(two);
		combine->setEnabled(two);
		QString s = t1.spec();
		if (two && !t2.spec().isEmpty())
			s += (combine->currentIndex() == 0 ? " & " : " | ") + t2.spec();
		preview->setText(s.isEmpty() ? tr("(empty)") : s);
	};

	for (TermUi *u : {&t1, &t2}) {
		connect(u->type, QOverload<int>::of(&QComboBox::currentIndexChanged),
			&dlg, [&](int) { refresh(); });
		connect(u->chan, &QComboBox::currentTextChanged, &dlg, [&](const QString&) { refresh(); });
		connect(u->slope, QOverload<int>::of(&QComboBox::currentIndexChanged),
			&dlg, [&](int) { refresh(); });
		connect(u->mode, QOverload<int>::of(&QComboBox::currentIndexChanged),
			&dlg, [&](int) { refresh(); });
		for (QLineEdit *e : {u->value, u->vmin, u->vmax, u->samples})
			connect(e, &QLineEdit::textChanged, &dlg, [&](const QString&) { refresh(); });
	}
	connect(second, &QCheckBox::toggled, &dlg, [&](bool) { refresh(); });
	connect(combine, QOverload<int>::of(&QComboBox::currentIndexChanged),
		&dlg, [&](int) { refresh(); });

	refresh();

	if (dlg.exec() == QDialog::Accepted) {
		const QString s = preview->text();
		line_edit_->setText(s == tr("(empty)") ? QString() : s);
		commit();
	}
}

}  // namespace prop
}  // namespace pv
