/*
***************************************************************************
*
* Protocol decoding of the logic analyzer channels with libsigrokdecode.
*
* Non-standard feature, used with the esp32_sigrok Rigol emulation which
* delivers all 16 digital channels with ":WAV:SOUR DIG" / ":WAV:DATA?".
*
* Built with libsigrokdecode when qmake finds it (DEFINES HAVE_SIGROKDECODE),
* otherwise available() returns false and nothing is decoded.
*
* This program is free software: you can redistribute it and/or modify
* it under the terms of the GNU General Public License as published by
* the Free Software Foundation, either version 3 of the License, or
* (at your option) any later version.
*
***************************************************************************
*/

#ifndef SIGROK_DECODER_H
#define SIGROK_DECODER_H

#include <QString>
#include <QStringList>
#include <QVector>
#include <QMap>
#include <QMutex>

struct sigrok_annotation
{
  qint64 start;      // first sample
  qint64 end;        // last sample
  int row;           // annotation row of the decoder, 0 = first
  QString text;      // longest text
  QString shorttext; // shortest text
};

struct sigrok_channel_info
{
  QString id;
  QString name;
  bool optional;
};

struct sigrok_option_info
{
  QString id;
  QString desc;
  QString def;            // default value as text
  QStringList values;     // allowed values, empty = free entry
  char type;              // 'i' integer, 'd' double, 's' string
};

struct sigrok_decoder_info
{
  QString id;
  QString longname;
  QString desc;
  QVector<sigrok_channel_info> channels;
  QVector<sigrok_option_info> options;
  QStringList rows;       // names of the annotation rows
};


class SigrokDecoder
{
public:
  SigrokDecoder();
  ~SigrokDecoder();

  bool available();                     // library present and initialised
  QString error();
  QVector<sigrok_decoder_info> decoders();   // all logic-input decoders

  // Configure: decoder id, channel id -> logic bit (0..15), option id -> value
  void configure(const QString &id, const QMap<QString, int> &channels,
                 const QMap<QString, QString> &options);
  void disable();
  bool enabled();
  QString decoder_id();
  QMap<QString, int> channel_map();
  QMap<QString, QString> option_map();

  // Decode one capture: n 16-bit words, D0 in bit 0
  void decode(const unsigned short *buf, int n, double samplerate);

  QVector<sigrok_annotation> annotations();
  QStringList row_names();

private:
  bool init_ok;
  bool is_enabled;
  QString err;
  QString dec_id;
  QMap<QString, int> chan_map;
  QMap<QString, QString> opt_map;
  QVector<sigrok_annotation> anns;
  QStringList rows;
  QMutex mutex;

public:
  // used by the C callback
  void add_annotation(qint64 start, qint64 end, int ann_class, char **texts, void *decoder);
};

#endif
