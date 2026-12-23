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
#include <QHeaderView>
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
  for(int i=0; i<16; i++)
  {
    chan[i] = new QCheckBox(QString("D%1").arg(i));
    chan[i]->setChecked(mainwindow->devparms.la_display_mask & (1 << i));
    cgrid->addWidget(chan[i], i / 8, i % 8);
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

  chanTable = new QTableWidget(0, 2);
  chanTable->setHorizontalHeaderLabels(QStringList() << "Decoder channel" << "Logic input");
  chanTable->horizontalHeader()->setStretchLastSection(true);
  chanTable->verticalHeader()->hide();

  optTable = new QTableWidget(0, 2);
  optTable->setHorizontalHeaderLabels(QStringList() << "Option" << "Value");
  optTable->horizontalHeader()->setStretchLastSection(true);
  optTable->verticalHeader()->hide();

  dvbox->addWidget(decoderBox);
  dvbox->addWidget(descLabel);
  dvbox->addWidget(chanTable, 1);
  dvbox->addWidget(optTable, 1);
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
  chanTable->setRowCount(0);
  optTable->setRowCount(0);

  if(idx < 1)
  {
    if(decoder->available())  descLabel->setText("");
    return;
  }

  const sigrok_decoder_info &info = decoders[idx - 1];
  descLabel->setText(info.desc);

  QMap<QString, int> saved_ch = decoder->channel_map();
  QMap<QString, QString> saved_opt = decoder->option_map();

  chanTable->setRowCount(info.channels.size());
  for(int i=0; i<info.channels.size(); i++)
  {
    const sigrok_channel_info &ci = info.channels[i];
    QTableWidgetItem *item = new QTableWidgetItem(ci.name + (ci.optional ? " (optional)" : ""));
    item->setData(Qt::UserRole, ci.id);
    item->setFlags(Qt::ItemIsEnabled);
    chanTable->setItem(i, 0, item);

    QComboBox *box = new QComboBox;
    limit_popup(box);
    box->addItem("-");
    for(int d=0; d<16; d++)  box->addItem(QString("D%1").arg(d));
    int sel = ci.optional ? 0 : (i + 1);     // default: required channels on D0, D1, ...
    if(use_saved && saved_ch.contains(ci.id))  sel = saved_ch.value(ci.id) + 1;
    box->setCurrentIndex(sel);
    chanTable->setCellWidget(i, 1, box);
  }

  optTable->setRowCount(info.options.size());
  for(int i=0; i<info.options.size(); i++)
  {
    const sigrok_option_info &oi = info.options[i];
    QTableWidgetItem *item = new QTableWidgetItem(oi.desc);
    item->setData(Qt::UserRole, oi.id);
    item->setFlags(Qt::ItemIsEnabled);
    optTable->setItem(i, 0, item);

    QString val = (use_saved && saved_opt.contains(oi.id)) ? saved_opt.value(oi.id) : oi.def;
    if(oi.values.size())
    {
      QComboBox *box = new QComboBox;
      limit_popup(box);
      box->addItems(oi.values);
      box->setCurrentText(val);
      optTable->setCellWidget(i, 1, box);
    }
    else
    {
      optTable->setItem(i, 1, new QTableWidgetItem(val));
    }
  }
  chanTable->resizeColumnToContents(0);
  optTable->resizeColumnToContents(0);
}


void UI_la_dialog::accept_clicked()
{
  int mask = 0;
  for(int i=0; i<16; i++)
  {
    if(chan[i]->isChecked())  mask |= (1 << i);
  }
  mainwindow->devparms.la_display_mask = mask;

  int idx = decoderBox->currentIndex();
  if(idx < 1)
  {
    decoder->disable();
  }
  else
  {
    QMap<QString, int> chans;
    for(int i=0; i<chanTable->rowCount(); i++)
    {
      QComboBox *box = (QComboBox *)chanTable->cellWidget(i, 1);
      chans.insert(chanTable->item(i, 0)->data(Qt::UserRole).toString(), box->currentIndex() - 1);
    }
    QMap<QString, QString> opts;
    for(int i=0; i<optTable->rowCount(); i++)
    {
      QString id = optTable->item(i, 0)->data(Qt::UserRole).toString();
      QComboBox *box = qobject_cast<QComboBox *>(optTable->cellWidget(i, 1));
      opts.insert(id, box ? box->currentText() : optTable->item(i, 1)->text());
    }
    decoder->configure(decoders[idx - 1].id, chans, opts);

    // the decoded channels are always shown
    for(auto it = chans.constBegin(); it != chans.constEnd(); ++it)
    {
      if(it.value() >= 0)  mainwindow->devparms.la_display_mask |= (1 << it.value());
    }
    mainwindow->devparms.la_display = 1;
    mainwindow->la_display_act->setChecked(true);
  }

  mainwindow->save_esp32_settings();
  accept();
}
