/*
***************************************************************************
*
* Non-standard features for the esp32_sigrok Rigol emulation (ESP32-S31):
* logic analyzer display, sigrok protocol decoding and signal generator.
*
* This program is free software: you can redistribute it and/or modify
* it under the terms of the GNU General Public License as published by
* the Free Software Foundation, either version 3 of the License, or
* (at your option) any later version.
*
***************************************************************************
*/

#include "mainwindow.h"
#include "la_dialog.h"
#include "awg_dialog.h"
#include <QInputDialog>


void UI_Mainwindow::toggle_la_display(bool on)
{
  devparms.la_display = on ? 1 : 0;

  if(!on)  devparms.labufsz = 0;

  waveForm->update();
}


void UI_Mainwindow::toggle_la_pin_names(bool on)
{
  QSettings settings;

  devparms.la_show_pin_names = on ? 1 : 0;

  settings.setValue("esp32/show_pin_names", devparms.la_show_pin_names);

  if(on && devparms.connected && !devparms.la_pin_name[0][0])
  {
    statusLabel->setText("This device doesn't report its pin names, update its firmware");
  }

  waveForm->update();
}


void UI_Mainwindow::open_la_dialog()
{
  UI_la_dialog dialog(this);

  if(dialog.exec() == QDialog::Accepted)  run_decoder();  // also when stopped

  waveForm->update();
}


/* the holdoff knob has too small steps for the milliseconds that are needed here */
void UI_Mainwindow::set_esp32_holdoff()
{
  bool ok;
  char str[128];

  if(!devparms.connected)
  {
    QMessageBox::information(this, "Trigger holdoff", "Connect to a device first.");
    return;
  }

  double ms = QInputDialog::getDouble(this, "Trigger holdoff",
                                      "Ignore edges for this long after a trigger (ms).\n"
                                      "To always start at the first byte of a message, use a bit more\n"
                                      "than its length, e.g. 40 for the UART test signal.",
                                      devparms.triggerholdoff * 1e3 < 0.001 ? 0 : devparms.triggerholdoff * 1e3,
                                      0, 10000, 3, &ok);
  if(!ok)  return;

  devparms.triggerholdoff = (ms > 1e-4) ? (ms / 1e3) : 1e-7;

  snprintf(str, 128, ":TRIG:HOLD %e", devparms.triggerholdoff);

  set_cue_cmd(str);

  statusLabel->setText(QString("Trigger holdoff: %1 ms").arg(ms));
}


/* the text "sump UUU" on the UART test output */
void UI_Mainwindow::set_esp32_test_baud()
{
  bool ok;

  if(!devparms.connected)
  {
    QMessageBox::information(this, "Test signal speed", "Connect to a device first.");
    return;
  }

  QStringList rates;
  rates << "2400" << "9600" << "19200" << "115200" << "460800" << "1000000";

  QString baud = QInputDialog::getItem(this, "Test signal speed",
                                       "Baud rate of the UART test signal.\n"
                                       "CH1 and CH2 can only follow 2400 baud. Set the\n"
                                       "protocol decoder to the same baud rate.",
                                       rates, 3, false, &ok);
  if(!ok)  return;

  set_cue_cmd(QString(":TEST:BAUD %1").arg(baud).toLatin1().data());

  statusLabel->setText(QString("UART test signal: %1 baud").arg(baud));
}


/* the esp32_sigrok firmware has no waveform recorder */
bool UI_Mainwindow::no_recorder()
{
  if(!devparms.is_esp32)  return false;

  statusLabel->setText("Waveform recording is not available on the ESP32");

  return true;
}


/* CH1 or CH2 as a logic signal in bit 16 or 17 of the samples for the decoder */
void UI_Mainwindow::slice_analog(int chn, unsigned int *buf, int n)
{
  const short *wav = devparms.wavebuf[chn];
  const double lsb = devparms.chanscale[chn] / 25.0;   // volts, sample 0 is the center of the screen
  int lo = wav[0], hi = wav[0];

  for(int i=1; i<n; i++)
  {
    if(wav[i] < lo)  lo = wav[i];
    if(wav[i] > hi)  hi = wav[i];
  }

  double level = (lo + hi) / 2.0,
         hyst = (hi - lo) / 10.0;    // noise on a slow edge must not give extra edges

  if(!devparms.dec_threshold_auto || ((hi - lo) < 10))   // no signal: tell high from low by the voltage
  {
    double volt = devparms.dec_threshold_auto ? 1.5 : devparms.dec_threshold;

    level = (volt + devparms.chanoffset[chn]) / lsb;
  }

  bool high = wav[0] > level;

  for(int i=0; i<n; i++)
  {
    if(high ? (wav[i] < (level - hyst)) : (wav[i] > (level + hyst)))  high = !high;

    if(high)  buf[i] |= (1u << (16 + chn));
  }
}


void UI_Mainwindow::run_decoder()
{
  unsigned int used = srd_decoder->used_bits();
  bool digital = used & 0xffff;
  int n = -1;

  if(!used || !devparms.is_esp32)  return;

  if(digital)
  {
    if(!devparms.la_display)
    {
      srd_decoder->clear("");
      return;
    }

    n = devparms.labufsz;
    devparms.dec_xorigin = devparms.la_xorigin;
  }

  for(int chn=0; chn<2; chn++)
  {
    if(!(used & (1u << (16 + chn))))  continue;

    if(!devparms.chandisplay[chn])
    {
      srd_decoder->clear(QString("The decoder uses CH%1, but CH%1 is off").arg(chn + 1));
      return;
    }

    if(n < 0)  devparms.dec_xorigin = devparms.xorigin[chn];
    if((n < 0) || (devparms.wavebufsz < n))  n = devparms.wavebufsz;
  }

  if(n < 2)
  {
    srd_decoder->clear("");
    return;
  }

  QVector<unsigned int> smpls(n, 0);

  if(digital)
  {
    for(int i=0; i<n; i++)  smpls[i] = devparms.labuf[i];
  }

  for(int chn=0; chn<2; chn++)
  {
    if(used & (1u << (16 + chn)))  slice_analog(chn, smpls.data(), n);
  }

  srd_decoder->decode(smpls.constData(), n, 1.0 / sample_interval(&devparms));
}


void UI_Mainwindow::export_annotations()
{
  // take the ones on the screen now, a running capture replaces them
  QVector<sigrok_annotation> anns = srd_decoder->annotations();
  double rate = 1.0 / sample_interval(&devparms);

  if(!srd_decoder->enabled() || anns.isEmpty())
  {
    QMessageBox::information(this, "Export decoder annotations",
                             "There is nothing decoded to export.\n"
                             "Choose a decoder with Math -> Decode.");
    return;
  }

  QString path = recent_savedir;
  if(!path.isEmpty())  path += "/";
  path = QFileDialog::getSaveFileName(this, "Export decoder annotations",
                                      path + srd_decoder->decoder_id() + "_annotations.txt",
                                      "Text files (*.txt);;All files (*)");
  if(path.isEmpty())  return;

  get_directory_from_path(recent_savedir, path.toLocal8Bit().data(), MAX_PATHLEN);

  QString errstr;
  if(!srd_decoder->export_text(path, anns, &errstr))
  {
    QMessageBox::critical(this, "Export decoder annotations", "Can not write the file: " + errstr);
    return;
  }

  statusLabel->setText(QString("Exported %1 annotations, %2 samples/s").arg(anns.size()).arg(rate, 0, 'f', 0));
}


void UI_Mainwindow::open_awg_dialog()
{
  if(!devparms.connected)
  {
    QMessageBox::information(this, "Signal generator", "Connect to a device first.");
    return;
  }

  if(devparms.awg_channel_cnt < 1)
  {
    QMessageBox::information(this, "Signal generator",
                             devparms.sys_pins_known ? QString("This chip has no DAC, so there is no signal generator.") :
                             QString("The %1 has no signal generator.").arg(devparms.modelname));
    return;
  }

  UI_awg_dialog dialog(this);

  dialog.exec();
}


void UI_Mainwindow::save_esp32_settings()
{
  QSettings settings;

  settings.setValue("esp32/la_mask", devparms.la_display_mask);

  if(devparms.dec_threshold_auto)  settings.remove("esp32/decoder_threshold");
  else  settings.setValue("esp32/decoder_threshold", devparms.dec_threshold);

  settings.remove("esp32_decoder_channels");
  settings.remove("esp32_decoder_options");

  if(!srd_decoder->enabled())
  {
    settings.remove("esp32/decoder");
    return;
  }

  settings.setValue("esp32/decoder", srd_decoder->decoder_id());

  QMap<QString, int> chans = srd_decoder->channel_map();
  settings.beginGroup("esp32_decoder_channels");
  for(auto it = chans.constBegin(); it != chans.constEnd(); ++it)  settings.setValue(it.key(), it.value());
  settings.endGroup();

  QMap<QString, QString> opts = srd_decoder->option_map();
  settings.beginGroup("esp32_decoder_options");
  for(auto it = opts.constBegin(); it != opts.constEnd(); ++it)  settings.setValue(it.key(), it.value());
  settings.endGroup();
}
