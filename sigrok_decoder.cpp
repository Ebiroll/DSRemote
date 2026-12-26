/*
***************************************************************************
*
* Protocol decoding of the logic analyzer channels with libsigrokdecode.
*
* This program is free software: you can redistribute it and/or modify
* it under the terms of the GNU General Public License as published by
* the Free Software Foundation, either version 3 of the License, or
* (at your option) any later version.
*
***************************************************************************
*/

#include "sigrok_decoder.h"

#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <algorithm>
#include <QFile>
#include <QTextStream>

#ifdef HAVE_SIGROKDECODE
#include <glib.h>
extern "C" {
#include <libsigrokdecode/libsigrokdecode.h>
}
#endif


SigrokDecoder::SigrokDecoder()
{
  init_ok = false;
  is_enabled = false;

#ifdef HAVE_SIGROKDECODE
  // SIGROKDECODE_DIR is honoured by the library itself, as an extra search path
  int ret = srd_init(NULL);
  if(ret != SRD_OK)
  {
    err = QString("srd_init: ") + srd_strerror(ret);
    return;
  }

  srd_log_loglevel_set(SRD_LOG_WARN);

  ret = srd_decoder_load_all();
  if(ret != SRD_OK)
  {
    err = QString("loading decoders: ") + srd_strerror(ret);
  }

  init_ok = (srd_decoder_list() != NULL);
  if(!init_ok && err.isEmpty())
  {
    err = "no protocol decoders found (set SIGROKDECODE_DIR to the decoders directory)";
  }
#else
  err = "DSRemote was built without libsigrokdecode";
#endif
}


SigrokDecoder::~SigrokDecoder()
{
#ifdef HAVE_SIGROKDECODE
  if(init_ok)  srd_exit();
#endif
}


bool SigrokDecoder::available()  { return init_ok; }
QString SigrokDecoder::error()   { return err; }
bool SigrokDecoder::enabled()    { return is_enabled; }
QString SigrokDecoder::decoder_id()  { return dec_id; }
QMap<QString, int> SigrokDecoder::channel_map()  { return chan_map; }
QMap<QString, QString> SigrokDecoder::option_map()  { return opt_map; }


#ifdef HAVE_SIGROKDECODE
static QString variant_to_text(GVariant *v, char *type)
{
  if(v == NULL)  { *type = 's';  return QString(); }

  if(g_variant_is_of_type(v, G_VARIANT_TYPE_STRING))
  {
    *type = 's';
    return QString(g_variant_get_string(v, NULL));
  }
  if(g_variant_is_of_type(v, G_VARIANT_TYPE_INT64))
  {
    *type = 'i';
    return QString::number((qlonglong)g_variant_get_int64(v));
  }
  if(g_variant_is_of_type(v, G_VARIANT_TYPE_DOUBLE))
  {
    *type = 'd';
    return QString::number(g_variant_get_double(v));
  }
  *type = 's';
  gchar *s = g_variant_print(v, FALSE);
  QString r(s);
  g_free(s);
  return r;
}


static bool has_logic_input(struct srd_decoder *dec)
{
  for(GSList *l = dec->inputs; l; l = l->next)
  {
    if(!strcmp((const char *)l->data, "logic"))  return true;
  }
  return false;
}
#endif


QVector<sigrok_decoder_info> SigrokDecoder::decoders()
{
  QVector<sigrok_decoder_info> list;

#ifdef HAVE_SIGROKDECODE
  if(!init_ok)  return list;

  for(const GSList *l = srd_decoder_list(); l; l = l->next)
  {
    struct srd_decoder *dec = (struct srd_decoder *)l->data;

    if(!has_logic_input(dec))  continue;  // stacked decoders are not supported

    sigrok_decoder_info info;
    info.id = dec->id;
    info.longname = dec->longname;
    info.desc = dec->desc;

    for(int opt=0; opt<2; opt++)
    {
      for(GSList *c = opt ? dec->opt_channels : dec->channels; c; c = c->next)
      {
        struct srd_channel *ch = (struct srd_channel *)c->data;
        sigrok_channel_info ci;
        ci.id = ch->id;
        ci.name = ch->name;
        ci.optional = opt;
        info.channels.append(ci);
      }
    }

    for(GSList *o = dec->options; o; o = o->next)
    {
      struct srd_decoder_option *so = (struct srd_decoder_option *)o->data;
      sigrok_option_info oi;
      oi.id = so->id;
      oi.desc = so->desc;
      oi.def = variant_to_text(so->def, &oi.type);
      for(GSList *v = so->values; v; v = v->next)
      {
        char t;
        oi.values.append(variant_to_text((GVariant *)v->data, &t));
      }
      info.options.append(oi);
    }

    for(GSList *r = dec->annotation_rows; r; r = r->next)
    {
      info.rows.append(((struct srd_decoder_annotation_row *)r->data)->desc);
    }

    list.append(info);
  }

  std::sort(list.begin(), list.end(), [](const sigrok_decoder_info &a, const sigrok_decoder_info &b)
            { return a.id < b.id; });
#endif

  return list;
}


void SigrokDecoder::configure(const QString &id, const QMap<QString, int> &channels,
                              const QMap<QString, QString> &options)
{
  QMutexLocker lock(&mutex);

  dec_id = id;
  chan_map = channels;
  opt_map = options;
  is_enabled = init_ok && !id.isEmpty();
  anns.clear();
  rows.clear();
  hint_text.clear();
}


void SigrokDecoder::disable()
{
  QMutexLocker lock(&mutex);

  is_enabled = false;
  anns.clear();
  hint_text.clear();
}


QVector<sigrok_annotation> SigrokDecoder::annotations()
{
  QMutexLocker lock(&mutex);

  return anns;
}


QStringList SigrokDecoder::row_names()
{
  QMutexLocker lock(&mutex);

  return rows;
}


bool SigrokDecoder::export_text(const QString &path, QVector<sigrok_annotation> list, QString *errstr)
{
  QString name = dec_id;

#ifdef HAVE_SIGROKDECODE
  struct srd_decoder *dec = init_ok ? srd_decoder_get_by_id(dec_id.toLatin1().data()) : NULL;
  if(dec && dec->name)  name = dec->name;
#endif

  std::stable_sort(list.begin(), list.end(), [](const sigrok_annotation &a, const sigrok_annotation &b)
                   { return (a.start != b.start) ? (a.start < b.start) : (a.row < b.row); });

  QFile f(path);
  if(!f.open(QIODevice::WriteOnly | QIODevice::Text))
  {
    *errstr = f.errorString();
    return false;
  }

  QTextStream out(&f);
  for(const sigrok_annotation &a : list)
  {
    out << a.start << "-" << a.end << " " << name << ": " << a.classname << ": " << a.text << "\n";
  }
  out.flush();
  if(!f.flush() || (f.error() != QFileDevice::NoError))
  {
    *errstr = f.errorString();
    return false;
  }

  return true;
}


QString SigrokDecoder::hint()
{
  QMutexLocker lock(&mutex);

  return hint_text;
}


unsigned int SigrokDecoder::used_bits()
{
  QMutexLocker lock(&mutex);
  unsigned int bits = 0;

  if(!is_enabled)  return 0;

  for(auto it = chan_map.constBegin(); it != chan_map.constEnd(); ++it)
  {
    if((it.value() >= 0) && (it.value() < 32))  bits |= (1u << it.value());
  }

  return bits;
}


void SigrokDecoder::clear(const QString &reason)
{
  QMutexLocker lock(&mutex);

  anns.clear();
  hint_text = reason;
}


QString SigrokDecoder::uart_hint(const unsigned int *buf, int n, double samplerate)
{
  static const int std_baud[] = { 300, 600, 1200, 2400, 4800, 9600, 14400, 19200, 28800, 38400, 57600, 115200,
                                   230400, 460800, 921600, 1000000 };

  if(!is_enabled || (dec_id != "uart") || (samplerate <= 0))  return QString();

  double baud = opt_map.value("baudrate").toDouble();
  if(baud <= 0)  return QString();

  // widths of the complete pulses on the decoded lines
  QVector<int> widths;
  for(auto it = chan_map.constBegin(); it != chan_map.constEnd(); ++it)
  {
    if((it.value() < 0) || (it.value() > 17))  continue;
    unsigned int m = 1u << it.value();
    int last_edge = -1;
    for(int i=1; i<n; i++)
    {
      if(!((buf[i] ^ buf[i - 1]) & m))  continue;
      if(last_edge >= 0)  widths.append(i - last_edge);
      last_edge = i;
    }
  }

  if(!widths.isEmpty())
  {
    std::sort(widths.begin(), widths.end());
    // A few short pulses are noise, or a frame that was cut off. Only when many are
    // shorter than a bit, the baud rate is really higher.
    int shortest = widths.first();
    int typical = widths.at(widths.size() / 5);
    bool too_fast = (typical >= 3) && (samplerate / typical > baud * 1.6);
    bool too_slow = (shortest >= 3) && (samplerate / shortest < baud / 1.6);
    double est = samplerate / (too_fast ? typical : shortest);
    if(too_fast || too_slow)
    {
      for(int b : std_baud)
      {
        if(fabs(est - b) < b * 0.2)  { est = b;  break; }
      }
      return QString("Decoder is set to %1 baud, but the signal looks like %2 baud").arg(baud).arg(est, 0, 'f', 0);
    }
  }

  if(samplerate / baud < 5)
  {
    return QString("Only %1 samples per bit: capture with a faster timebase").arg(samplerate / baud, 0, 'f', 1);
  }

  return QString();
}


void SigrokDecoder::add_annotation(qint64 start, qint64 end, int ann_class, char **texts, void *decoder)
{
#ifdef HAVE_SIGROKDECODE
  struct srd_decoder *dec = (struct srd_decoder *)decoder;

  int row = 0, idx = 0;
  bool found = false;

  for(GSList *r = dec->annotation_rows; r && !found; r = r->next, idx++)
  {
    struct srd_decoder_annotation_row *ar = (struct srd_decoder_annotation_row *)r->data;
    for(GSList *c = ar->ann_classes; c; c = c->next)
    {
      if(GPOINTER_TO_INT(c->data) == ann_class)
      {
        row = idx;
        found = true;
        break;
      }
    }
  }
  if(!found)
  {
    if(dec->annotation_rows)  return;  // class not shown in any row (e.g. warnings)
    row = ann_class;
  }

  sigrok_annotation a;
  a.start = start;
  a.end = end;
  a.row = row;
  char **cls = (char **)g_slist_nth_data(dec->annotations, ann_class);
  if(cls && cls[0])  a.classname = cls[1] ? cls[1] : cls[0];
  if(texts && texts[0])
  {
    a.text = texts[0];
    int last = 0;
    while(texts[last + 1])  last++;
    a.shorttext = texts[last];
  }
  anns.append(a);
#else
  (void)start; (void)end; (void)ann_class; (void)texts; (void)decoder;
#endif
}


#ifdef HAVE_SIGROKDECODE
static void ann_callback(struct srd_proto_data *pdata, void *cb_data)
{
  SigrokDecoder *self = (SigrokDecoder *)cb_data;
  struct srd_proto_data_annotation *pda = (struct srd_proto_data_annotation *)pdata->data;

  self->add_annotation(pdata->start_sample, pdata->end_sample, pda->ann_class,
                       pda->ann_text, pdata->pdo->di->decoder);
}
#endif


void SigrokDecoder::decode(const unsigned int *buf, int n, double samplerate)
{
#ifdef HAVE_SIGROKDECODE
  QMutexLocker lock(&mutex);

  anns.clear();
  hint_text.clear();

  if(!is_enabled || (n < 2) || (samplerate <= 0))  return;

  hint_text = uart_hint(buf, n, samplerate);

  struct srd_decoder *dec = srd_decoder_get_by_id(dec_id.toLatin1().data());
  if(dec == NULL)  return;

  rows.clear();
  for(GSList *r = dec->annotation_rows; r; r = r->next)
  {
    rows.append(((struct srd_decoder_annotation_row *)r->data)->desc);
  }
  if(rows.isEmpty())
  {
    for(GSList *a = dec->annotations; a; a = a->next)  rows.append(((char **)a->data)[1]);
  }

  struct srd_session *sess = NULL;
  if(srd_session_new(&sess) != SRD_OK)  return;

  GHashTable *opts = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, (GDestroyNotify)g_variant_unref);
  for(GSList *o = dec->options; o; o = o->next)
  {
    struct srd_decoder_option *so = (struct srd_decoder_option *)o->data;
    if(!opt_map.contains(so->id) || (so->def == NULL))  continue;
    QByteArray val = opt_map.value(so->id).toUtf8();
    GVariant *v;
    if(g_variant_is_of_type(so->def, G_VARIANT_TYPE_INT64))
      v = g_variant_new_int64(val.toLongLong());
    else if(g_variant_is_of_type(so->def, G_VARIANT_TYPE_DOUBLE))
      v = g_variant_new_double(val.toDouble());
    else
      v = g_variant_new_string(val.data());
    g_hash_table_insert(opts, g_strdup(so->id), g_variant_ref_sink(v));
  }

  struct srd_decoder_inst *di = srd_inst_new(sess, dec->id, opts);
  g_hash_table_destroy(opts);
  if(di == NULL)
  {
    srd_session_destroy(sess);
    return;
  }

  GHashTable *chans = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, (GDestroyNotify)g_variant_unref);
  for(auto it = chan_map.constBegin(); it != chan_map.constEnd(); ++it)
  {
    if(it.value() < 0)  continue;
    g_hash_table_insert(chans, g_strdup(it.key().toLatin1().data()),
                        g_variant_ref_sink(g_variant_new_int32(it.value())));
  }
  int ret = srd_inst_channel_set_all(di, chans);
  g_hash_table_destroy(chans);

  if(ret == SRD_OK)
  {
    srd_session_metadata_set(sess, SRD_CONF_SAMPLERATE, g_variant_new_uint64((guint64)llround(samplerate)));
    srd_pd_output_callback_add(sess, SRD_OUTPUT_ANN, ann_callback, this);

    if(srd_session_start(sess) == SRD_OK)
    {
      srd_session_send(sess, 0, n, (const uint8_t *)buf, (uint64_t)n * 4, 4);
    }
  }

  srd_session_destroy(sess);
#else
  (void)buf; (void)n; (void)samplerate;
#endif
}
