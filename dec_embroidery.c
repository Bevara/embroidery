/*
 *			GPAC - Multimedia Framework C SDK
 *
 *  This file is part of GPAC / embroidery reader filter. embroidery.c reads the
 *  file and draws it; here is only what GPAC sees.
 */

#include <gpac/filters.h>
#include <gpac/constants.h>

#include "embroidery.h"

typedef struct
{
	GF_FilterPid *ipid, *opid;
	Bool is_playing;
	char ext[8];
} GF_EmbDecCtx;

static GF_Err embdec_configure_pid(GF_Filter *filter, GF_FilterPid *pid, Bool is_remove)
{
	const GF_PropertyValue *p;
	GF_EmbDecCtx *ctx = (GF_EmbDecCtx *)gf_filter_get_udta(filter);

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

	/* most of these formats have no signature: the extension says which one it is */
	p = gf_filter_pid_get_property(pid, GF_PROP_PID_FILE_EXT);
	ctx->ext[0] = 0;
	if (p && p->value.string && strlen(p->value.string) < sizeof(ctx->ext))
		strcpy(ctx->ext, p->value.string);

	ctx->ipid = pid;
	gf_filter_pid_set_framing_mode(pid, GF_TRUE);

	if (!ctx->opid)
	{
		ctx->opid = gf_filter_pid_new(filter);
	}

	gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_STREAM_TYPE, &PROP_UINT(GF_STREAM_VISUAL));
	gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_CODECID, &PROP_UINT(GF_CODECID_RAW));
	/* set here and not only once decoded: the graph is resolved before any
	 * data flows */
	gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_PIXFMT, &PROP_UINT(GF_PIXEL_RGB));

	return GF_OK;
}

static Bool embdec_process_event(GF_Filter *filter, const GF_FilterEvent *evt)
{
	GF_EmbDecCtx *ctx = (GF_EmbDecCtx *)gf_filter_get_udta(filter);
	switch (evt->base.type)
	{
	case GF_FEVT_PLAY:
		ctx->is_playing = GF_TRUE;
		return GF_FALSE;
	case GF_FEVT_STOP:
		ctx->is_playing = GF_FALSE;
		return GF_FALSE;
	default:
		return GF_FALSE;
	}
}

static GF_Err embdec_process(GF_Filter *filter)
{
	GF_FilterPacket *pck;
	u8 *data;
	u32 size;
	EmbDesign design;
	int err;
	GF_EmbDecCtx *ctx = (GF_EmbDecCtx *)gf_filter_get_udta(filter);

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
	data = (u8 *)gf_filter_pck_get_data(pck, &size);
	if (!data)
	{
		gf_filter_pid_drop_packet(ctx->ipid);
		return GF_IO_ERR;
	}

	err = emb_read(&design, ctx->ext, data, size);
	gf_filter_pid_drop_packet(ctx->ipid);
	if (err != EMB_OK)
	{
		GF_LOG(GF_LOG_ERROR, GF_LOG_CODEC, ("[EmbDec] Not an embroidery file that can be read (%s, %d)\n", ctx->ext, err));
		return err == EMB_ERR_MEMORY ? GF_OUT_OF_MEM : GF_NON_COMPLIANT_BITSTREAM;
	}

	{
		u32 width, height;
		u8 *output;
		GF_FilterPacket *dst_pck;

		emb_size(&design, &width, &height);

		gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_WIDTH, &PROP_UINT(width));
		gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_HEIGHT, &PROP_UINT(height));
		gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_STRIDE, &PROP_UINT(width * 3));
		gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_PIXFMT, &PROP_UINT(GF_PIXEL_RGB));

		dst_pck = gf_filter_pck_new_alloc(ctx->opid, width * height * 3, &output);
		if (!dst_pck)
		{
			emb_release(&design);
			return GF_OUT_OF_MEM;
		}
		emb_draw(&design, width, height, output);
		emb_release(&design);

		gf_filter_pck_set_cts(dst_pck, 0);
		gf_filter_pck_set_sap(dst_pck, GF_FILTER_SAP_1);
		gf_filter_pck_send(dst_pck);
	}

	gf_filter_pid_set_eos(ctx->opid);
	return GF_EOS;
}

static void embdec_finalize(GF_Filter *filter)
{
}

/* No MIME type here: a filter that has some is only given the files that come with
 * one of them, and web servers have types of their own for these. */
static const GF_FilterCapability EmbDecCaps[] =
	{
		CAP_UINT(GF_CAPS_INPUT, GF_PROP_PID_STREAM_TYPE, GF_STREAM_FILE),
		CAP_STRING(GF_CAPS_INPUT, GF_PROP_PID_FILE_EXT, EMB_EXTENSIONS),
		CAP_UINT(GF_CAPS_OUTPUT, GF_PROP_PID_STREAM_TYPE, GF_STREAM_VISUAL),
		CAP_UINT(GF_CAPS_OUTPUT, GF_PROP_PID_CODECID, GF_CODECID_RAW),
};

GF_FilterRegister EmbDecoderRegister = {
	.name = "embdec",
	GF_FS_SET_DESCRIPTION("Embroidery reader")
		GF_FS_SET_HELP("This filter draws the designs of embroidery machines, stitch by stitch: PES, PEC, DST, DSB, U01, EXP, JEF, SEW, XXX, VP3 and HUS files.")
			.private_size = sizeof(GF_EmbDecCtx),
	SETCAPS(EmbDecCaps),
	.configure_pid = embdec_configure_pid,
	.process = embdec_process,
	.process_event = embdec_process_event,
	.finalize = embdec_finalize,
};

const GF_FilterRegister * EMSCRIPTEN_KEEPALIVE embdec_register(GF_FilterSession *session)
{
	return &EmbDecoderRegister;
}

#include "filter_register.h"
__attribute__((constructor))
void register_embdec(void) {
    gf_filter_auto_register("embdec", embdec_register);
}
