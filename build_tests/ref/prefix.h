/* prefix.h : rename reference-library symbols so both implementations can be
 * linked into one binary (reference = pristine library, current = modified). */
#define FSE_compress                     ref_FSE_compress
#define FSE_compress2                    ref_FSE_compress2
#define FSE_compress_wksp                ref_FSE_compress_wksp
#define FSE_compressBound                ref_FSE_compressBound
#define FSE_createCTable                 ref_FSE_createCTable
#define FSE_freeCTable                   ref_FSE_freeCTable
#define FSE_buildCTable                  ref_FSE_buildCTable
#define FSE_buildCTable_wksp             ref_FSE_buildCTable_wksp
#define FSE_writeNCount                  ref_FSE_writeNCount
#define FSE_NCountWriteBound             ref_FSE_NCountWriteBound
#define FSE_normalizeCount               ref_FSE_normalizeCount
#define FSE_compress_usingCTable         ref_FSE_compress_usingCTable
#define FSE_compress_usingCTable_wksp    ref_FSE_compress_usingCTable_wksp

#define FSE_createDTable                 ref_FSE_createDTable
#define FSE_freeDTable                   ref_FSE_freeDTable
#define FSE_buildDTable                  ref_FSE_buildDTable
#define FSE_buildDTable_rle              ref_FSE_buildDTable_rle
#define FSE_buildDTable_raw              ref_FSE_buildDTable_raw
#define FSE_decompress_usingDTable       ref_FSE_decompress_usingDTable
#define FSE_decompress_wksp              ref_FSE_decompress_wksp
#define FSE_decompress                   ref_FSE_decompress

#define FSE_readNCount                   ref_FSE_readNCount
#define FSE_versionNumber                ref_FSE_versionNumber
#define FSE_isError                      ref_FSE_isError
#define FSE_getErrorName                 ref_FSE_getErrorName

#define HUF_compress                     ref_HUF_compress
#define HUF_compress2                    ref_HUF_compress2
#define HUF_compress4X_wksp              ref_HUF_compress4X_wksp
#define HUF_compress1X                   ref_HUF_compress1X
#define HUF_compress1X_wksp              ref_HUF_compress1X_wksp
#define HUF_compress4X_repeat            ref_HUF_compress4X_repeat
#define HUF_compress1X_repeat            ref_HUF_compress1X_repeat
#define HUF_compressBound                ref_HUF_compressBound
#define HUF_compress_usingCTable         ref_HUF_compress_usingCTable
#define HUF_compress4X_usingCTable       ref_HUF_compress4X_usingCTable
#define HUF_compress1X_usingCTable       ref_HUF_compress1X_usingCTable
#define HUF_writeCTable                  ref_HUF_writeCTable
#define HUF_readStats                    ref_HUF_readStats
#define HUF_readCTable                   ref_HUF_readCTable
#define HUF_validateCTable               ref_HUF_validateCTable
#define HUF_estimateCompressedSize       ref_HUF_estimateCompressedSize
#define HUF_buildCTable                  ref_HUF_buildCTable
#define HUF_buildCTable_wksp             ref_HUF_buildCTable_wksp
#define HUF_optimalTableLog              ref_HUF_optimalTableLog
#define HUF_getNbBits                    ref_HUF_getNbBits
#define HUF_readDTableX1                 ref_HUF_readDTableX1
#define HUF_readDTableX1_wksp            ref_HUF_readDTableX1_wksp
#define HUF_readDTableX2                 ref_HUF_readDTableX2
#define HUF_readDTableX2_wksp            ref_HUF_readDTableX2_wksp
#define HUF_decompress1X1                ref_HUF_decompress1X1
#define HUF_decompress1X2                ref_HUF_decompress1X2
#define HUF_decompress4X1                ref_HUF_decompress4X1
#define HUF_decompress4X2                ref_HUF_decompress4X2
#define HUF_decompress4X_DCtx            ref_HUF_decompress4X_DCtx
#define HUF_decompress4X_hufOnly         ref_HUF_decompress4X_hufOnly
#define HUF_decompress4X_hufOnly_wksp    ref_HUF_decompress4X_hufOnly_wksp
#define HUF_decompress1X_DCtx            ref_HUF_decompress1X_DCtx
#define HUF_decompress1X_DCtx_wksp       ref_HUF_decompress1X_DCtx_wksp
#define HUF_decompress1X1_DCtx           ref_HUF_decompress1X1_DCtx
#define HUF_decompress1X1_DCtx_wksp      ref_HUF_decompress1X1_DCtx_wksp
#define HUF_decompress1X2_DCtx           ref_HUF_decompress1X2_DCtx
#define HUF_decompress1X2_DCtx_wksp      ref_HUF_decompress1X2_DCtx_wksp
#define HUF_decompress4X1_DCtx_wksp_bmi2 ref_HUF_decompress4X1_DCtx_wksp_bmi2
#define HUF_decompress4X2_DCtx_wksp_bmi2 ref_HUF_decompress4X2_DCtx_wksp_bmi2
#define HUF_readDTableX1_wksp            ref_HUF_readDTableX1_wksp
#define HUF_decompress1X_usingDTable     ref_HUF_decompress1X_usingDTable
#define HUF_decompress1X1_usingDTable    ref_HUF_decompress1X1_usingDTable
#define HUF_decompress1X2_usingDTable    ref_HUF_decompress1X2_usingDTable
#define HUF_decompress4X_usingDTable     ref_HUF_decompress4X_usingDTable
#define HUF_decompress4X1_usingDTable    ref_HUF_decompress4X1_usingDTable
#define HUF_decompress4X2_usingDTable    ref_HUF_decompress4X2_usingDTable
#define HUF_decompress1X_usingDTable_bmi2 ref_HUF_decompress1X_usingDTable_bmi2
#define HUF_decompress1X1_DCtx_wksp_bmi2 ref_HUF_decompress1X1_DCtx_wksp_bmi2
#define HUF_decompress4X_usingDTable_bmi2 ref_HUF_decompress4X_usingDTable_bmi2
#define HUF_decompress4X_hufOnly_wksp_bmi2 ref_HUF_decompress4X_hufOnly_wksp_bmi2
#define HUF_decompress                   ref_HUF_decompress
#define HUF_selectDecoder                ref_HUF_selectDecoder
#define HUF_getNbBits                    ref_HUF_getNbBits
#define HUF_getNbBitsFast                ref_HUF_getNbBitsFast
#define HUF_getCTableSize                ref_HUF_getCTableSize
#define HUF_isError                      ref_HUF_isError
#define HUF_getErrorName                 ref_HUF_getErrorName

#define HIST_count                       ref_HIST_count
#define HIST_count_simple                ref_HIST_count_simple
#define HIST_count_wksp                  ref_HIST_count_wksp

/* internal, shared between templates */
#define FSE_normalizeCount_fse           ref_FSE_normalizeCount_fse
#define FSE_count_generic                ref_FSE_count_generic
#define FSE_compress_usingCTable_generic ref_FSE_compress_usingCTable_generic
#define HUF_compressWeights              ref_HUF_compressWeights
#define HUF_compressCTable_internal      ref_HUF_compressCTable_internal
#define HUF_compress_internal            ref_HUF_compress_internal
#define HUF_compress4X_usingCTable_internal ref_HUF_compress4X_usingCTable_internal
#define HUF_compress1X_usingCTable_internal ref_HUF_compress1X_usingCTable_internal
#define HUF_fillDTableX2Level2           ref_HUF_fillDTableX2Level2
#define HUF_fillDTableX2                 ref_HUF_fillDTableX2
#define HUF_compress4X_wksp_bmi2         ref_HUF_compress4X_wksp_bmi2
#define HUF_decompress4X1_DCtx_wksp_bmi2 ref_HUF_decompress4X1_DCtx_wksp_bmi2
#define HUF_decompress4X2_DCtx_wksp_bmi2 ref_HUF_decompress4X2_DCtx_wksp_bmi2

/* non-static helpers inside fse_compress.c / hist.c */
#define FSE_buildCTable_raw              ref_FSE_buildCTable_raw
#define FSE_buildCTable_rle              ref_FSE_buildCTable_rle
#define FSE_optimalTableLog              ref_FSE_optimalTableLog
#define FSE_optimalTableLog_internal     ref_FSE_optimalTableLog_internal
#define HIST_countFast                   ref_HIST_countFast
#define HIST_countFast_wksp              ref_HIST_countFast_wksp
#define HIST_isError                     ref_HIST_isError
#define HUF_decompress4X1_DCtx           ref_HUF_decompress4X1_DCtx
#define HUF_decompress4X2_DCtx           ref_HUF_decompress4X2_DCtx
#define HUF_decompress4X1_DCtx_wksp      ref_HUF_decompress4X1_DCtx_wksp
#define HUF_decompress4X2_DCtx_wksp      ref_HUF_decompress4X2_DCtx_wksp


