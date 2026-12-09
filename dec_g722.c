/*
 *			GPAC - Multimedia Framework C SDK
 *
 *  This file is part of GPAC / G.722 decoder filter, based on libg722
 *  (https://github.com/sippy/libg722: CMU 1993 and Steve Underwood 2005, both
 *  unrestricted / public domain, Sippy Software 2014-2025, BSD-2-Clause).
 *
 *  ITU-T G.722 is wideband (16 kHz) sub-band ADPCM: one octet per pair of
 *  samples, 64 kbit/s. At 56 and 48 kbit/s the same octets carry one or two
 *  bits of auxiliary data in their low end, which the decoder must ignore -
 *  nothing in a raw stream says which mode it was coded in.
 *
 *  A .g722 file is that octet stream and nothing else: no header, no rate, no
 *  mode. The filter takes the whole file and decodes it at once. Its two
 *  options default to what nearly every raw G.722 file is - 64 kbit/s, one
 *  code word per octet, as ffmpeg, RTP (RFC 3551) and the ITU test sequences
 *  carry it - since the player page cannot pass a filter argument (with=
 *  only names modules).
 *
 *  The output is 16-bit mono at 16 kHz.
 */

#include <gpac/filters.h>
#include <gpac/constants.h>
#include <string.h>

#include "g722.h"
#include "g722_decoder.h"

#define G722DEC_RATE 16000
/* output sent in packets of one second */
#define G722DEC_PACKET_OCTETS (G722DEC_RATE / 2)

typedef struct
{
	/* options */
	u32 bitrate;
	Bool packed;

	GF_FilterPid *ipid, *opid;
} GF_G722DecCtx;

static GF_Err g722dec_configure_pid(GF_Filter *filter, GF_FilterPid *pid, Bool is_remove)
{
	GF_G722DecCtx *ctx = (GF_G722DecCtx *)gf_filter_get_udta(filter);
	if (is_remove)
	{
		if (ctx->opid)
		{
			gf_filter_pid_remove(ctx->opid);
			ctx->opid = NULL;
		}
		ctx->ipid = NULL;
		return GF_OK;
	}
	if (!gf_filter_pid_check_caps(pid))
		return GF_NOT_SUPPORTED;

	/* validated here rather than through an enum: a "|" list in the option
	   table would turn the default into an index, and the filter would
	   receive 0 */
	if ((ctx->bitrate != 64000) && (ctx->bitrate != 56000) && (ctx->bitrate != 48000))
	{
		GF_LOG(GF_LOG_ERROR, GF_LOG_CODEC, ("[G722Dec] bitrate must be 64000, 56000 or 48000, got %u\n", ctx->bitrate));
		return GF_BAD_PARAM;
	}

	ctx->ipid = pid;
	gf_filter_pid_set_framing_mode(pid, GF_TRUE);

	if (!ctx->opid)
		ctx->opid = gf_filter_pid_new(filter);

	/* G.722 has a single geometry, so everything is final here, where GPAC
	   resolves the graph */
	gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_STREAM_TYPE, &PROP_UINT(GF_STREAM_AUDIO));
	gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_CODECID, &PROP_UINT(GF_CODECID_RAW));
	gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_AUDIO_FORMAT, &PROP_UINT(GF_AUDIO_FMT_S16));
	gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_SAMPLE_RATE, &PROP_UINT(G722DEC_RATE));
	gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_TIMESCALE, &PROP_UINT(G722DEC_RATE));
	gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_NUM_CHANNELS, &PROP_UINT(1));
	gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_CHANNEL_LAYOUT, &PROP_LONGUINT(GF_AUDIO_CH_FRONT_CENTER));
	return GF_OK;
}

static GF_Err g722dec_process(GF_Filter *filter)
{
	GF_FilterPacket *pck;
	const u8 *data;
	u32 size, done = 0;
	u64 cts = 0;
	u8 *shifted = NULL;
	u32 shift = 0;
	G722_DEC_CTX *dec;
	GF_G722DecCtx *ctx = (GF_G722DecCtx *)gf_filter_get_udta(filter);

	pck = gf_filter_pid_get_packet(ctx->ipid);
	if (!pck)
	{
		if (gf_filter_pid_is_eos(ctx->ipid))
		{
			gf_filter_pid_set_eos(ctx->opid);
			return GF_EOS;
		}
		return GF_OK;
	}
	data = gf_filter_pck_get_data(pck, &size);
	if (!data || !size)
	{
		gf_filter_pid_drop_packet(ctx->ipid);
		return GF_IO_ERR;
	}

	/* An octet of a G.722 stream holds the 2 high-band bits on top and the 6
	   low-band bits below, whatever the mode; at 56 and 48 kbit/s the lowest
	   one or two of those are auxiliary data. libg722, unpacked, expects the
	   7- or 6-bit code word right-aligned instead, so the auxiliary bits are
	   shifted out here. With this, its output is identical to the ITU
	   reference outputs (G.191 STL, outsp1/2/3.bin) in all three modes. */
	if (!ctx->packed && (ctx->bitrate != 64000))
	{
		shift = (ctx->bitrate == 56000) ? 1 : 2;
		shifted = (u8 *)gf_malloc(G722DEC_PACKET_OCTETS);
		if (!shifted)
		{
			gf_filter_pid_drop_packet(ctx->ipid);
			return GF_OUT_OF_MEM;
		}
	}

	dec = g722_decoder_new((int)ctx->bitrate, ctx->packed ? G722_PACKED : G722_DEFAULT);
	if (!dec)
	{
		if (shifted)
			gf_free(shifted);
		gf_filter_pid_drop_packet(ctx->ipid);
		return GF_OUT_OF_MEM;
	}

	/* the decoder keeps its state between calls, so the file is decoded in
	   one-second slices, each sent as it comes */
	while (done < size)
	{
		u8 *output;
		int samples;
		u32 n = size - done;
		GF_FilterPacket *dst_pck;
		if (n > G722DEC_PACKET_OCTETS)
			n = G722DEC_PACKET_OCTETS;
		/* at most 2 samples per octet unpacked, 8/6 * 2 packed at 48 kbit/s */
		dst_pck = gf_filter_pck_new_alloc(ctx->opid, n * 3 * 2, &output);
		if (!dst_pck)
		{
			if (shifted)
				gf_free(shifted);
			g722_decoder_destroy(dec);
			gf_filter_pid_drop_packet(ctx->ipid);
			return GF_OUT_OF_MEM;
		}
		if (shifted)
		{
			u32 i;
			for (i = 0; i < n; i++)
				shifted[i] = data[done + i] >> shift;
			samples = g722_decode(dec, shifted, (int)n, (int16_t *)output);
		}
		else
			samples = g722_decode(dec, data + done, (int)n, (int16_t *)output);
		done += n;
		if (samples <= 0)
		{
			gf_filter_pck_discard(dst_pck);
			continue;
		}
		gf_filter_pck_truncate(dst_pck, (u32)samples * 2);
		gf_filter_pck_set_cts(dst_pck, cts);
		gf_filter_pck_set_duration(dst_pck, (u32)samples);
		gf_filter_pck_set_sap(dst_pck, GF_FILTER_SAP_1);
		gf_filter_pck_send(dst_pck);
		cts += (u32)samples;
	}
	if (shifted)
		gf_free(shifted);
	g722_decoder_destroy(dec);
	gf_filter_pid_drop_packet(ctx->ipid);

	if (!cts)
		return GF_NON_COMPLIANT_BITSTREAM;
	gf_filter_pid_set_eos(ctx->opid);
	return GF_EOS;
}

static const GF_FilterCapability G722DecCaps[] =
	{
		CAP_UINT(GF_CAPS_INPUT, GF_PROP_PID_STREAM_TYPE, GF_STREAM_FILE),
		CAP_STRING(GF_CAPS_INPUT, GF_PROP_PID_FILE_EXT, "g722|722"),
		CAP_STRING(GF_CAPS_INPUT, GF_PROP_PID_MIME, "audio/G722|audio/g722"),
		CAP_UINT(GF_CAPS_OUTPUT, GF_PROP_PID_STREAM_TYPE, GF_STREAM_AUDIO),
		CAP_UINT(GF_CAPS_OUTPUT, GF_PROP_PID_CODECID, GF_CODECID_RAW),
};

#define OFFS(_n) #_n, offsetof(GF_G722DecCtx, _n)
static const GF_FilterArgs G722DecArgs[] =
	{
		{OFFS(bitrate), "coding mode in bit/s: 64000, 56000 or 48000. At 56000 and 48000 the low one or two bits of each octet are auxiliary data. Raw G.722 does not carry it", GF_PROP_UINT, "64000", NULL, 0},
		{OFFS(packed), "code words of 7 or 6 bits packed back to back instead of one per octet (56000 and 48000 only)", GF_PROP_BOOL, "false", NULL, 0},
		{0}};

GF_FilterRegister G722DecoderRegister = {
	.name = "g722dec",
	GF_FS_SET_DESCRIPTION("G.722 decoder")
		GF_FS_SET_HELP("This filter decodes raw ITU-T G.722 wideband audio (.g722) using libg722, to 16-bit mono at 16 kHz. Raw G.722 carries no header: the coding mode defaults to 64 kbit/s, one code word per octet.")
			.private_size = sizeof(GF_G722DecCtx),
	.args = G722DecArgs,
	SETCAPS(G722DecCaps),
	.configure_pid = g722dec_configure_pid,
	.process = g722dec_process,
};

const GF_FilterRegister *EMSCRIPTEN_KEEPALIVE g722dec_register(GF_FilterSession *session)
{
	return &G722DecoderRegister;
}

#include "filter_register.h"
__attribute__((constructor))
void register_g722dec(void) {
    gf_filter_auto_register("g722dec", g722dec_register);
}
