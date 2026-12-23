/*
***************************************************************************
*
* Logic analyzer channels and sigrok protocol decoder setup, see la_dialog.h
*
* This program is free software: you can redistribute it and/or modify
* it under the terms of the GNU General Public License as published by
* the Free Software Foundation, either version 3 of the License, or
* (at your option) any later version.
*
***************************************************************************
*/

#include "la_dialog.h"
#include "mainwindow.h"
#include <QFormLayout>
#include <QMessageBox>
#include <QAbstractItemView>
#include <QFontMetrics>


/* Let the list of a combobox scroll instead of opening over the full height of the
 * screen, some desktops (e.g. WSL) can't show or scroll a list that is too high.
 */
static void limit_popup(QComboBox *box)
{
  box->setStyleSheet("QComboBox { combobox-popup: 0; }");
  box->setMaxVisibleItems(12);
  box->view()->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
}


UI_la_dialog::UI_la_dialog(UI_Mainwindow *parent) : QDialog(parent)
{
  mainwindow = parent;
  decoder = mainwindow->srd_decoder;

  setWindowTitle("Logic analyzer & protocol decoder");
  setMinimumSize(560, 520);

  QGroupBox *chanBox = new QGroupBox("Channels to show");
  QGridLayout *cgrid = new QGridLayout;
  int columns = mainwindow->devparms.la_pin_name[0][0] ? 4 : 8;  // the names with the pins are longer
  for(int i=0; i<16; i++)
  {
    chan[i] = new QCheckBox(la_long_name(&mainwindow->devparms, i));
    chan[i]->setChecked(mainwindow->devparms.la_display_mask & (1 << i));
    cgrid->addWidget(chan[i], i / columns, i % columns);
  }
  chanBox->setLayout(cgrid);

  QGroupBox *decBox = new QGroupBox("sigrok protocol decoder (decoded on this PC)");
  QVBoxLayout *dvbox = new QVBoxLayout;

  decoderBox = new QComboBox;
  decoderBox->addItem("None");
  limit_popup(decoderBox);
  descLabel = new QLabel;
  descLabel->setWordWrap(true);

  if(decoder->available())
  {
    decoders = decoder->decoders();

    // most used decoders first
    int pos = 0;
    for(const char *id : {"uart", "i2c", "spi", "can", "pwm", "onewire_link"})
    {
      for(int i=pos; i<decoders.size(); i++)
      {
        if(decoders[i].id == id)
        {
          decoders.move(i, pos++);
          break;
        }
      }
    }

    for(int i=0; i<decoders.size(); i++)
    {
      decoderBox->addItem(decoders[i].id + "  -  " + decoders[i].longname);
    }
  }
  else
  {
    decoderBox->setEnabled(false);
    descLabel->setText("Protocol decoding is not available: " + decoder->error());
  }

  /* Don't use a table with editable cells here: with Qt 6.4 on Wayland (e.g. WSL) clicking
   * on such a cell ends in an endless recursion in QAbstractItemView::inputMethodEvent().
   */
  scroll = new QScrollArea;
  scroll->setWidgetResizable(true);

  dvbox->addWidget(decoderBox);
  dvbox->addWidget(descLabel);
  dvbox->addWidget(scroll, 1);

  thresholdEdit = new QLineEdit;
  thresholdEdit->setPlaceholderText("automatic: halfway between low and high");
  if(!mainwindow->devparms.dec_threshold_auto)
  {
    thresholdEdit->setText(QString::number(mainwindow->devparms.dec_threshold));
  }
  QHBoxLayout *thbox = new QHBoxLayout;
  thbox->addWidget(new QLabel("Threshold for CH1/CH2 (V):"));
  thbox->addWidget(thresholdEdit, 1);
  dvbox->addLayout(thbox);
  decBox->setLayout(dvbox);

  QPushButton *okButton = new QPushButton("OK");
  QPushButton *cancelButton = new QPushButton("Cancel");
  QHBoxLayout *buttons = new QHBoxLayout;
  buttons->addStretch(1);
  buttons->addWidget(okButton);
  buttons->addWidget(cancelButton);

  QVBoxLayout *vbox = new QVBoxLayout;
  vbox->addWidget(chanBox);
  vbox->addWidget(decBox, 1);
  vbox->addLayout(buttons);
  setLayout(vbox);

  int cur = 0;
  if(decoder->enabled())
  {
    for(int i=0; i<decoders.size(); i++)
    {
      if(decoders[i].id == decoder->decoder_id())  cur = i + 1;
    }
  }
  decoderBox->setCurrentIndex(cur);
  fill_decoder(cur, true);

  connect(decoderBox, SIGNAL(currentIndexChanged(int)), this, SLOT(decoder_changed(int)));
  connect(okButton, SIGNAL(clicked()), this, SLOT(accept_clicked()));
  connect(cancelButton, SIGNAL(clicked()), this, SLOT(reject()));
}


void UI_la_dialog::decoder_changed(int idx)
{
  fill_decoder(idx, false);
}


void UI_la_dialog::fill_decoder(int idx, bool use_saved)
{
  chanBoxes.clear();
  optWidgets.clear();

  QWidget *form = new QWidget;
  QVBoxLayout *fvbox = new QVBoxLayout(form);
  scroll->setWidget(form);  // deletes the previous one

  if(idx < 1)
  {
    if(decoder->available())  descLabel->setText("");
    return;
  }

  const sigrok_decoder_info &info = decoders[idx - 1];
  descLabel->setText(info.desc);

  QMap<QString, int> saved_ch = decoder->channel_map();
  QMap<QString, QString> saved_opt = decoder->option_map();

  QGroupBox *inputBox = new QGroupBox("Inputs");
  QFormLayout *inputForm = new QFormLayout(inputBox);
  for(int i=0; i<info.channels.size(); i++)
  {
    const sigrok_channel_info &ci = info.channels[i];

    QComboBox *box = new QComboBox;
    limit_popup(box);
    box->addItem("-");
    for(int d=0; d<16; d++)  box->addItem(la_long_name(&mainwindow->devparms, d));
    for(int c=0; c<2; c++)
    {
      QString name = QString("CH%1").arg(c + 1);
      if(mainwindow->devparms.ch_pin_name[c][0])  name += QString(" (%1)").arg(mainwindow->devparms.ch_pin_name[c]);
      box->addItem(name + " analog");
    }
    int sel = ci.optional ? 0 : ((i % 16) + 1);     // default: required channels on D0, D1, ...
    if(use_saved && saved_ch.contains(ci.id))  sel = saved_ch.value(ci.id) + 1;
    box->setCurrentIndex(sel);

    inputForm->addRow(ci.name + (ci.optional ? " (optional)" : ""), box);
    chanBoxes.append(box);
  }
  fvbox->addWidget(inputBox);

  if(info.options.size())
  {
    QGroupBox *optionBox = new QGroupBox("Options");
    QFormLayout *optionForm = new QFormLayout(optionBox);
    for(int i=0; i<info.options.size(); i++)
    {
      const sigrok_option_info &oi = info.options[i];
      QString val = (use_saved && saved_opt.contains(oi.id)) ? saved_opt.value(oi.id) : oi.def;
      QWidget *widget;

      if(oi.values.size())
      {
        QComboBox *box = new QComboBox;
        limit_popup(box);
        box->addItems(oi.values);
        box->setCurrentText(val);
        widget = box;
      }
      else
      {
        widget = new QLineEdit(val);
      }

      optionForm->addRow(oi.desc, widget);
      optWidgets.append(widget);
    }
    fvbox->addWidget(optionBox);
  }

  fvbox->addStretch(1);
}


void UI_la_dialog::accept_clicked()
{
  bool ok = true;
  QString volt = thresholdEdit->text().trimmed();
  double threshold = volt.isEmpty() ? 0 : volt.toDouble(&ok);
  if(!ok)
  {
    QMessageBox::warning(this, "Protocol decoder", QString("\"%1\" is not a valid voltage for the threshold").arg(volt));
    thresholdEdit->setFocus();
    return;
  }

  int mask = 0;
  for(int i=0; i<16; i++)
  {
    if(chan[i]->isChecked())  mask |= (1 << i);
  }
  int idx = decoderBox->currentIndex();
  if(idx < 1)
  {
    mainwindow->devparms.la_display_mask = mask;
    decoder->disable();
  }
  else
  {
    const sigrok_decoder_info &info = decoders[idx - 1];

    QMap<QString, int> chans;
    for(int i=0; i<chanBoxes.size(); i++)
    {
      chans.insert(info.channels[i].id, chanBoxes[i]->currentIndex() - 1);
    }

    QMap<QString, QString> opts;
    for(int i=0; i<optWidgets.size(); i++)
    {
      const sigrok_option_info &oi = info.options[i];
      QComboBox *box = qobject_cast<QComboBox *>(optWidgets[i]);
      QString val = box ? box->currentText() : ((QLineEdit *)optWidgets[i])->text().trimmed();

      ok = true;
      if(oi.type == 'i')  val.toLongLong(&ok);
      if(oi.type == 'd')  val.toDouble(&ok);
      if(!ok)
      {
        QMessageBox::warning(this, "Protocol decoder", QString("\"%1\" is not a valid number for: %2").arg(val, oi.desc));
        optWidgets[i]->setFocus();
        return;
      }
      opts.insert(oi.id, val);
    }
    decoder->configure(decoders[idx - 1].id, chans, opts);

    mainwindow->devparms.la_display_mask = mask;

    // the decoded channels are always shown
    bool digital = false;
    for(auto it = chans.constBegin(); it != chans.constEnd(); ++it)
    {
      if(it.value() < 0)  continue;
      if(it.value() < 16)
      {
        mainwindow->devparms.la_display_mask |= (1 << it.value());
        digital = true;
      }
      else if(!mainwindow->devparms.chandisplay[it.value() - 16])
      {
        if(it.value() == 16)  mainwindow->ch1ButtonClicked();
        else  mainwindow->ch2ButtonClicked();
      }
    }
    if(digital)
    {
      mainwindow->devparms.la_display = 1;
      mainwindow->la_display_act->setChecked(true);
    }
  }

  mainwindow->devparms.dec_threshold_auto = volt.isEmpty();
  if(!volt.isEmpty())  mainwindow->devparms.dec_threshold = threshold;

  mainwindow->save_esp32_settings();
  accept();
}
