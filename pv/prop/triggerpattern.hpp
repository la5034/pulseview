/*
 * LA5034 trigger-pattern builder property.
 *
 * NOT UPSTREAMABLE, and deliberately so: SR_CONF_TRIGGER_PATTERN's syntax is
 * defined by the DRIVER, not by sigrok. hameg-hmo's patterns look like
 * "0101XX"; the Hantek LA5034's look like "range:A7:A0=0x10..0x60". A builder
 * that knows one grammar cannot live in generic PulseView code, so this is a
 * local fork while patches 0001 and 0002 stay generic.
 *
 * It is a plain String property with a "..." button that opens a dialog and
 * writes a spec back into the same line edit. The text field stays canonical:
 * anything the dialog can build can also be typed, and hand-typed specs keep
 * working untouched.
 */
#ifndef PULSEVIEW_PV_PROP_TRIGGERPATTERN_HPP
#define PULSEVIEW_PV_PROP_TRIGGERPATTERN_HPP

#include <QLineEdit>
#include <QPushButton>
#include <QWidget>

#include "property.hpp"

namespace pv {
namespace prop {

class TriggerPattern : public Property
{
	Q_OBJECT

public:
	TriggerPattern(QString name, QString desc, Getter getter, Setter setter);

	QWidget* get_widget(QWidget *parent, bool auto_commit) override;
	void update_widget() override;
	void commit() override;

private Q_SLOTS:
	void on_text_edited(const QString&);
	void on_build_clicked();

private:
	QWidget *widget_;
	QLineEdit *line_edit_;
	QPushButton *build_button_;
};

}  // namespace prop
}  // namespace pv

#endif
