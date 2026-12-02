/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Additional terms under GPLv3 section 7: see LICENSE. */
/*
 * libjpeg-turbo 3 decodes 12- and 16-bit JPEGs too (medical and lossless
 * images; browsers don't show them either), through a second and third copy
 * of most of the decoder: 92 KB of the player's code for covers that don't
 * exist. jdmaster.c reaches them only through these set-up functions; with
 * them defined here, failing as libjpeg does for a precision it can't handle,
 * the 12- and 16-bit objects stay out of the player. Such a cover fails like
 * a damaged one (library.c's error handler), and the album shows no art. If
 * libjpeg ever pulled those objects in for something else, the link would
 * fail on the duplicates rather than misbehave.
 */
#include <stdio.h>
#include <jpeglib.h>
#include <jerror.h>

#define NO_PRECISION(name) \
    void name(j_decompress_ptr cinfo); \
    void name(j_decompress_ptr cinfo) { ERREXIT1(cinfo, JERR_BAD_PRECISION, cinfo->data_precision); }
#define NO_PRECISION_B(name) \
    void name(j_decompress_ptr cinfo, boolean b); \
    void name(j_decompress_ptr cinfo, boolean b) { (void)b; ERREXIT1(cinfo, JERR_BAD_PRECISION, cinfo->data_precision); }

NO_PRECISION_B(j12init_d_main_controller)
NO_PRECISION_B(j12init_d_coef_controller)
NO_PRECISION_B(j12init_d_post_controller)
NO_PRECISION_B(j12init_d_diff_controller)
NO_PRECISION(j12init_inverse_dct)
NO_PRECISION(j12init_upsampler)
NO_PRECISION(j12init_color_deconverter)
NO_PRECISION(j12init_1pass_quantizer)
NO_PRECISION(j12init_2pass_quantizer)
NO_PRECISION(j12init_merged_upsampler)
NO_PRECISION(j12init_lossless_decompressor)
NO_PRECISION_B(j16init_d_main_controller)
NO_PRECISION_B(j16init_d_post_controller)
NO_PRECISION_B(j16init_d_diff_controller)
NO_PRECISION(j16init_upsampler)
NO_PRECISION(j16init_color_deconverter)
NO_PRECISION(j16init_lossless_decompressor)

/*
 * The same for three 8-bit parts artdec.c never asks for: the merged
 * upsampler (only with do_fancy_upsampling off), colour quantizing (only with
 * quantize_colors on) and the float IDCT (only with JDCT_FLOAT; artdec.c uses
 * JDCT_IFAST). 22 KB of code. Each fails as an unsupported setting would.
 */
#define NOT_USED(name) \
    void name(j_decompress_ptr cinfo); \
    void name(j_decompress_ptr cinfo) { ERREXIT(cinfo, JERR_NOT_COMPILED); }
NOT_USED(jinit_merged_upsampler)
NOT_USED(jinit_1pass_quantizer)
NOT_USED(jinit_2pass_quantizer)
/* Called per block through a method pointer set up in jddctmgr.c. */
void jpeg_idct_float(j_decompress_ptr cinfo, jpeg_component_info *compptr, JCOEFPTR coef,
                     JSAMPARRAY out, JDIMENSION col);
void jpeg_idct_float(j_decompress_ptr cinfo, jpeg_component_info *compptr, JCOEFPTR coef,
                     JSAMPARRAY out, JDIMENSION col)
{
    (void)compptr; (void)coef; (void)out; (void)col;
    ERREXIT(cinfo, JERR_NOT_COMPILED);
}
