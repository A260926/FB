
#include <map>
#include <deque>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <algorithm>
#include <string>
#include <array>
#include <limits>
#include <assert.h>

#include "avilib.h"
#include "avidef.h"
#include "common.h"
#include "reader.h"


#if defined(_WIN32) || defined(__clang__)
	#define LLU "%llu"
#elif defined(__gnug__)
	#define LLU "%lu"
#else
	#define LLU "%ull"
#endif

using std::string;
using std::ifstream;
using std::streampos;
using std::deque;
using std::memset;

avilib::AviReader::AviReader()
{
}

avilib::AviReader::~AviReader()
{
	_f.close();
}

#if defined(__GNUG__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmultichar"
#endif
bool avilib::AviReader::open( const char *filename )
{
	char tag[ 5 ] = {0};
	uint32_t size = 0;
	bool b_audio = false;
	int32_t i_streamHeader = 0;
	m_useMovieOffset = false;
	char message[512];
	clear_log();

	m_moviOffs.clear();
	m_frameIdxs.clear();
	odml_frameIdxs.clear();
	m_superIndex.clear();
	m_fieldStreams.clear();
	_f.open( filename, ifstream::binary );
	if( !_f.good() ){
		log( "Cannot parse, file is bad." );
		return false;
	}
	{
		std::streamoff begin = _f.tellg();
		_f.seekg( 0, ifstream::end );
		m_fileSize = (uint64_t)_f.tellg();
		_f.seekg( begin, ifstream::beg );
	}

	_f.seekg(0,ifstream::beg);
	for(;_f.good();)
	{
		int64_t pos = _f.tellg();
		if( !_f.read( tag, 4 ) ) break;

		snprintf( message, 512, "%s @ " LLU, tag, (uint64_t)pos );
		log( message );

		if( *(uint32_t *)tag == (uint32_t)'KNUJ' ){
			_f.read( (char *)&size, 4 );
			_f.seekg(size,ifstream::cur);
		}
		else if( *(uint32_t *)tag == (uint32_t)'FFIR' ){
			_f.read( (char *)&size, 4 );  // file size
		}
		else if( *(uint32_t *)tag == (uint32_t)' IVA' ){
			continue;
		}
		else if( *(uint32_t *)tag == (uint32_t)'XIVA' ){
			continue; // OPENDML: AVIX, further RIFF chunk(s)
		}
		else if( *(uint32_t *)tag == (uint32_t)'TSIL' ){
			_f.read( (char *)&size, 4 );  // 1st: file size
		}
		else if( *(uint32_t *)tag == (uint32_t)'lrdh' ){
			continue;
		}
		else if( *(uint32_t *)tag == (uint32_t)'hiva' ){
			_f.read( (char *)&size, 4 );  // AVIMAINHEADER
			if( size != sizeof( avilib::AVIMAINHEADER ) - 8 )
				return false;
			m_avimHeader.fcc = *(FOURCC*)tag;
			m_avimHeader.cb = size;
			_f.read( (char *)&m_avimHeader + 8, m_avimHeader.cb );
			snprintf( message, 512, "AVIMAINHEADER (\n  dwFlags=0x%x,\n  dwWidth=%i,\n  dwHeight=%i,\n  dwStreams=%i,\n  dwInitialFrames=%i,\n  dwMaxBytesPerSec=%i\n  dwMicroSecPerFrame=%i\n  dwPaddingGranularity=%i\n  dwSuggestedBufferSize=%i\n  dwTotalFrames=%i\n)",
					m_avimHeader.dwFlags, m_avimHeader.dwWidth, m_avimHeader.dwHeight, m_avimHeader.dwStreams, m_avimHeader.dwInitialFrames, m_avimHeader.dwMaxBytesPerSec, m_avimHeader.dwMicroSecPerFrame, m_avimHeader.dwPaddingGranularity, m_avimHeader.dwSuggestedBufferSize, m_avimHeader.dwTotalFrames );
			log( message );
		}
		else if( *(uint32_t *)tag == (uint32_t)'lrts' ){
			if( i_streamHeader >= 2 ) return false;
			_f.read( (char *)&m_avisHeader[i_streamHeader], sizeof(avilib::AVISTREAMHEADER) );
			b_audio = m_avisHeader[i_streamHeader].fccType._ == (uint32_t)'sdua';
			if( !b_audio )
				m_videoStreamIdx = i_streamHeader;

			snprintf( message, 512, "AVISTREAMHEADER (\n  fccType=%c%c%c%c,\n  fccHandler=%c%c%c%c,\n  dwFlags=%i,\n  wPriority=%i,\n  wLanguage=%i,\n  dwInitialFrames=%i\n  dwScale=%i\n  dwRate=%i\n  dwStart=%i\n  dwLength=%i\n  dwSuggestedBufferSize=%i\n  dwQuality=%i\n  dwSampleSize=%i\n  rcFrame.left=%i\n  rcFrame.top=%i\n  rcFrame.right=%i\n  rcFrame.bottom=%i\n)",
					m_avisHeader[i_streamHeader].fccType.fcc[0] ? m_avisHeader[i_streamHeader].fccType.fcc[0] : '?',
					m_avisHeader[i_streamHeader].fccType.fcc[1] ? m_avisHeader[i_streamHeader].fccType.fcc[1] : '?',
					m_avisHeader[i_streamHeader].fccType.fcc[2] ? m_avisHeader[i_streamHeader].fccType.fcc[2] : '?',
					m_avisHeader[i_streamHeader].fccType.fcc[3] ? m_avisHeader[i_streamHeader].fccType.fcc[3] : '?',
					m_avisHeader[i_streamHeader].fccHandler.fcc[0] ? m_avisHeader[i_streamHeader].fccHandler.fcc[0] : '?',
					m_avisHeader[i_streamHeader].fccHandler.fcc[1] ? m_avisHeader[i_streamHeader].fccHandler.fcc[1] : '?',
					m_avisHeader[i_streamHeader].fccHandler.fcc[2] ? m_avisHeader[i_streamHeader].fccHandler.fcc[2] : '?',
					m_avisHeader[i_streamHeader].fccHandler.fcc[3] ? m_avisHeader[i_streamHeader].fccHandler.fcc[3] : '?',
					m_avisHeader[i_streamHeader].dwFlags,
					m_avisHeader[i_streamHeader].wPriority,
					m_avisHeader[i_streamHeader].wLanguage,
					m_avisHeader[i_streamHeader].dwInitialFrames,
					m_avisHeader[i_streamHeader].dwScale,
					m_avisHeader[i_streamHeader].dwRate,
					m_avisHeader[i_streamHeader].dwStart,
					m_avisHeader[i_streamHeader].dwLength,
					m_avisHeader[i_streamHeader].dwSuggestedBufferSize,
					m_avisHeader[i_streamHeader].dwQuality,
					m_avisHeader[i_streamHeader].dwSampleSize,
					m_avisHeader[i_streamHeader].rcFrame.left,
					m_avisHeader[i_streamHeader].rcFrame.top,
					m_avisHeader[i_streamHeader].rcFrame.right,
					m_avisHeader[i_streamHeader].rcFrame.bottom
					);
			log( message );
			i_streamHeader++;
		}
		else if( *(uint32_t *)tag == (uint32_t)'hrts' ){
			// int z=0;
		}
		else if( *(uint32_t *)tag == (uint32_t)'frts' ){
			_f.read( (char *)&size, 4 );
			if( b_audio ){
				_f.read( (char *)&m_waveformat, std::min( size, (uint32_t)sizeof(avilib::WAVEFORMATEX) ) );
				if( m_waveformat.wFormatTag == WAVE_FORMAT_EXTENSIBLE ){
					_f.seekg(-(std::streamoff)sizeof(avilib::WAVEFORMATEX),ifstream::cur);
					_f.read( (char *)&m_waveformatExt, (uint32_t)sizeof(avilib::WAVEFORMATEXTENSIBLE) );
					if( size>sizeof(avilib::WAVEFORMATEXTENSIBLE) )
						_f.seekg(size-sizeof(avilib::WAVEFORMATEXTENSIBLE),ifstream::cur);
					snprintf( message, 512, "WAVEFORMATEXTENSIBLE (\n  wFormatTag=0x%04x,\n  nChannels=%i,\n  nAvgBytesPerSec=%i,\n  nSamplesPerSec=%i,\n  wBitsPerSample=%i,\n  nBlockAlign=%i,\n  SubFormat=...,\n  wSamplesPerBlock=%i,\n  dwChannelMask=%i\n)",
							m_waveformat.wFormatTag, m_waveformat.nChannels, m_waveformat.nAvgBytesPerSec,
							m_waveformat.nSamplesPerSec, m_waveformat.wBitsPerSample, m_waveformat.nBlockAlign,
							m_waveformatExt.Samples.wSamplesPerBlock, m_waveformatExt.dwChannelMask);
				} else if( m_waveformat.wFormatTag == WAVE_FORMAT_MPEG ){
					_f.seekg(-(std::streamoff)sizeof(avilib::WAVEFORMATEX),ifstream::cur);
					_f.read( (char *)&m_waveformatMpeg12, (uint32_t)sizeof(avilib::MPEG1WAVEFORMAT) );
					if( size>sizeof(avilib::MPEG1WAVEFORMAT) )
						_f.seekg((std::streamoff)size-sizeof(avilib::MPEG1WAVEFORMAT),ifstream::cur);
					snprintf( message, 512, "MPEG1WAVEFORMAT (\n  wFormatTag=0x%04x,\n  nChannels=%i,\n  nAvgBytesPerSec=%i,\n  nSamplesPerSec=%i,\n  wBitsPerSample=%i,\n  nBlockAlign=%i,\n  dwHeadBitrate=%i,\n  dwPTSHigh=%i,\n  dwPTSLow=%i,\n  fwHeadFlags=%i,\n  fwHeadLayer=%i,\n  fwHeadMode=%i,\n  fwHeadModeExt=%i,\n  wHeadEmphasis%i\n)",
							m_waveformat.wFormatTag, m_waveformat.nChannels, m_waveformat.nAvgBytesPerSec,
							m_waveformat.nSamplesPerSec, m_waveformat.wBitsPerSample, m_waveformat.nBlockAlign,
							m_waveformatMpeg12.dwHeadBitrate, m_waveformatMpeg12.dwPTSHigh, m_waveformatMpeg12.dwPTSLow,
							m_waveformatMpeg12.fwHeadFlags, m_waveformatMpeg12.fwHeadLayer, m_waveformatMpeg12.fwHeadMode,
							m_waveformatMpeg12.fwHeadModeExt, m_waveformatMpeg12.wHeadEmphasis );
				} else if( m_waveformat.wFormatTag == WAVE_FORMAT_MPEGLAYER3 ){
					_f.seekg(-(std::streamoff)sizeof(avilib::WAVEFORMATEX),ifstream::cur);
					_f.read( (char *)&m_waveformatMP3, (uint32_t)sizeof(avilib::MPEGLAYER3WAVEFORMAT) );
					if( size>sizeof(avilib::MPEGLAYER3WAVEFORMAT) )
						_f.seekg(size-sizeof(avilib::MPEGLAYER3WAVEFORMAT),ifstream::cur);
					snprintf( message, 512, "MPEGLAYER3WAVEFORMAT (\n  wFormatTag=0x%04x,\n  nChannels=%i,\n  nAvgBytesPerSec=%i,\n  nSamplesPerSec=%i,\n  wBitsPerSample=%i,\n  nBlockAlign=%i\n  fdwFlags%i,\n  nBlockSize%i,\n  nCodecDelay%i,\n  nFramesPerBlock%i,\n  wID=%i\n)",
							m_waveformat.wFormatTag, m_waveformat.nChannels, m_waveformat.nAvgBytesPerSec,
							m_waveformat.nSamplesPerSec, m_waveformat.wBitsPerSample, m_waveformat.nBlockAlign,
							m_waveformatMP3.fdwFlags, m_waveformatMP3.nBlockSize, m_waveformatMP3.nCodecDelay, m_waveformatMP3.nFramesPerBlock,
							m_waveformatMP3.wID);
				} else {
					if( size>sizeof(avilib::WAVEFORMATEX) )
						_f.seekg(size-sizeof(avilib::WAVEFORMATEX),ifstream::cur);
					snprintf( message, 512, "WAVEFORMATEX (\n  wFormatTag=0x%04x,\n  nChannels=%i,\n  nAvgBytesPerSec=%i,\n  nSamplesPerSec=%i,\n  wBitsPerSample=%i,\n  nBlockAlign=%i\n)",
							m_waveformat.wFormatTag, m_waveformat.nChannels, m_waveformat.nAvgBytesPerSec,
							m_waveformat.nSamplesPerSec, m_waveformat.wBitsPerSample, m_waveformat.nBlockAlign );
				}
				log( message );
			} else {
				_f.read( (char *)&m_bitmapInfo, std::min( size, (uint32_t)sizeof(avilib::BITMAPINFO) ) );
				if( size>sizeof(avilib::BITMAPINFO) )
					_f.seekg(size-sizeof(avilib::BITMAPINFO),ifstream::cur);
				snprintf( message, 512, "BITMAPINFO (\n  biWidth=%i,\n  biHeight=%i,\n  biPlanes=%i,\n  biBitCount=%i,\n  biCompression=%s,\n  biSizeImage=%i,\n  biXPelsPerMeter=%i,\n  biYPelsPerMeter=%i,\n  biClrUsed=%i,\n  biClrImportant=%i,\n)",
						m_bitmapInfo.biWidth, m_bitmapInfo.biHeight, m_bitmapInfo.biPlanes,
						m_bitmapInfo.biBitCount, m_bitmapInfo.biCompression.fcc, m_bitmapInfo.biSizeImage,
						m_bitmapInfo.biXPelsPerMeter, m_bitmapInfo.biYPelsPerMeter,
						m_bitmapInfo.biClrUsed, m_bitmapInfo.biClrImportant);
				log( message );
			}
		}
		else if( *(uint32_t *)tag == (uint32_t)'OFNI' ){
			continue;
		}
		else if( *(uint32_t *)tag == (uint32_t)'TFSI' ){
			_f.read( (char *)&size, 4 );
			_f.seekg(size,ifstream::cur);
		}
		else if( *(uint32_t *)tag == (uint32_t)'nrts' ){
			_f.read( (char *)&size, 4 );
			_f.seekg(size-4,ifstream::cur);
		}
		else if( *(uint32_t *)tag == (uint32_t)'ivom' ){
			// the movie list, here is the data.
			m_moviOffs.push_back((size_t)_f.tellg() - 4);
			_f.seekg(size-4, ifstream::cur);
		}
		else if( *(uint32_t *)tag == (uint32_t)'1xdi' ){
			_f.read( (char *)&size, 4 );
			uint8_t *p = new uint8_t[size], *p0 = p;
			size = (uint32_t)_f.read((char *)p,size).gcount();
			for (size_t i=0; i<size/sizeof(AVIOLDINDEX); i++) {
				AVIOLDINDEX *idx = (AVIOLDINDEX *)p;
				p += sizeof(AVIOLDINDEX);
				
				if( idx->dwChunkId._ == ' cer' )
					continue;

				DMLINDEX dml_index;
				memset( &dml_index, 0x0, sizeof(dml_index) );
				dml_index.dwChunkId = idx->dwChunkId;
				dml_index.u32_flags = idx->dwFlags;
				dml_index.i64_offset = idx->dwOffset;
				dml_index.u32_size = idx->dwSize;
				dml_index.field_entry = false;
				dml_index.field_valid = false;
				string fcc = idx->dwChunkId.fcc;
				int32_t stream_idx = atoi(fcc.substr(0,2).c_str());
				m_frameIdxs[stream_idx].push_back(dml_index);
/*
				switch(m_videoStreamIdx){
				case 0:
					if( idx->dwChunkId._ == (uint32_t)'cd00' || idx->dwChunkId._ == (uint32_t)'bd00' )//'bw10' )
						m_frameIdxs[stream_idx].push_back(dml_index);
					break;
				case 1:
					if( idx->dwChunkId._ == (uint32_t)'cd10' || idx->dwChunkId._ == (uint32_t)'bd10' )//'bw10' )
						m_frameIdxs[stream_idx].push_back(dml_index);
					break;
				}
 */
			}
			snprintf( message, 512, "%x AVIOLDINDEX", size/( uint32_t )sizeof(AVIOLDINDEX));
			log( message );
			delete [] p0;
		}
		else if( *(uint32_t *)tag == (uint32_t)'lmdo' ){
			continue;
		}
		else if( *(uint32_t *)tag == (uint32_t)'hlmd' ){
			_f.read( (char *)&size, 4 );
			_f.read((char *)&m_odmlExt, sizeof(avilib::ODMLExtendedAVIHeader));
			_f.seekg(size - sizeof(avilib::ODMLExtendedAVIHeader),ifstream::cur);
			snprintf( message, 512, "ODMLExtendedAVIHeader ( dwTotalFrames=%i )", m_odmlExt.dwTotalFrames); log( message );
		}
		else if( *(uint32_t *)tag == (uint32_t)'lhmd' ){
			_f.read( (char *)&size, 4 );
			_f.seekg(size,ifstream::cur);
		}
		else if( *(uint32_t *)tag == (uint32_t)'xdni' ){
			_f.read( (char *)&size, 4 );  // AVISUPERINDEX
			streampos superindex_end = _f.tellg() + (streampos)size;

			avilib::AVISUPERINDEX super_index;
			super_index.fcc._ = *((uint32_t *)&tag);
			super_index.cb = size;
			_f.read( (char *)&super_index + 8, sizeof(avilib::AVISUPERINDEX)-8 );

			string fcc = super_index.dwChunkId.fcc;
			int32_t stream_idx = atoi(fcc.substr(0,2).c_str());

			bool super_field = super_index.bIndexSubType == AVI_INDEX_2FIELD;
			if( AVI_INDEX_OF_INDEXES != super_index.bIndexType ) log( "Warning: AVI_INDEX_OF_INDEXES != super_index.bIndexType" );
			if( super_field ) m_fieldStreams[ stream_idx ] = true;
			deque<avilib::AVISUPERINDEX_ENTRY> entries;

			for( uint32_t i=0; i<super_index.nEntriesInUse; i++ )
			{
				avilib::AVISUPERINDEX_ENTRY entry;
				_f.read( (char *)&entry, sizeof(avilib::AVISUPERINDEX_ENTRY) );
				entries.push_back(entry);
			}

			snprintf( message, 512, "%ux AVISUPERINDEX_ENTRY (%s)%s", super_index.nEntriesInUse, fcc.c_str(), super_field ? " [2FIELD]" : "" ); log( message );

			for( avilib::AVISUPERINDEX_ENTRY &entry : entries ){
				_f.seekg( entry.qwOffset, ifstream::beg );
				avilib::AVISTDINDEX std_index;
				memset( &std_index, 0x0, sizeof(avilib::AVISTDINDEX));
				_f.read( (char *)&std_index, sizeof(avilib::AVISTDINDEX) );

				if( std_index.dwChunkId._ == ' cer' )
					continue;

				std::array<uint32_t,6> allowed = {
					(uint32_t)'cd00', (uint32_t)'bd00', (uint32_t)'cd10', (uint32_t)'bd10',
					(uint32_t)'bw00', (uint32_t)'bw10' };

				if( std::find( allowed.begin(),allowed.end(), std_index.dwChunkId._ ) != allowed.end() ){

					if( AVI_INDEX_OF_CHUNKS != std_index.bIndexType ) log( "Warning: AVI_INDEX_OF_CHUNKS != std_index.bIndexType" );

					// validate the per-track entry width against the super index
					uint32_t expected_longs = super_field ? 3u : 2u;
					bool block_field = std_index.wLongsPerEntry == 3u &&
					                   std_index.bIndexSubType == AVI_INDEX_SUB_2FIELD;
					if( std_index.wLongsPerEntry != expected_longs || block_field != super_field ){
						log( "Error: standard index entry width/subtype mismatch" );
						return false;
					}
					uint32_t entry_bytes = std_index.wLongsPerEntry * sizeof( DWORD );
					uint32_t header_payload = sizeof(avilib::AVISTDINDEX) - 8;
					// validate the space the declared entries occupy inside cb
					if( std_index.cb < header_payload ||
					    (uint64_t)std_index.nEntriesInUse * entry_bytes >
					        (uint64_t)std_index.cb - header_payload ){
						log( "Error: standard index entries do not fit cb" );
						return false;
					}

					{
						uint8_t *p = new uint8_t[std_index.cb], *p0 = p;
						_f.read( (char *)p, std_index.cb );
						for( uint32_t j=0; j<std_index.nEntriesInUse; j++ )
						{
							DMLINDEX dml_index;
							memset( &dml_index, 0x0, sizeof(dml_index) );
							dml_index.dwChunkId = std_index.dwChunkId;
							dml_index.field_entry = block_field;
							dml_index.absolute = true; // OpenDML offsets are absolute file offsets

							// frame offset: validate the base addition instead of
							// trusting a wrapped pointer
							uint32_t raw_size;
							if( block_field )
							{
								avilib::AVISTDINDEX_FIELD_ENTRY *idx = (avilib::AVISTDINDEX_FIELD_ENTRY *)p;
								p += entry_bytes;

								if( std_index.qwBaseOffset > std::numeric_limits<uint64_t>::max() - idx->dwOffset ){
									delete [] p0; return false;
								}
								uint64_t frame_off = std_index.qwBaseOffset + idx->dwOffset;
								raw_size = idx->dwSize;
								uint32_t frame_size = raw_size & 0x7FFFFFFFu;

								dml_index.i64_offset = (int64_t)frame_off;
								dml_index.u32_size = frame_size;
								dml_index.u32_flags = ( raw_size & 0x80000000u ) ? 0u : AVIIF_KEYFRAME;

								// whole frame must stay inside the file
								bool frame_in_file = frame_off <= m_fileSize &&
									frame_size <= m_fileSize - frame_off;
								if( !frame_in_file ){
									log( "Error: 2FIELD index entry points past end of file" );
									delete [] p0; return false;
								}
								// field offset uses the same base and the cut must
								// land strictly inside the frame (both fields non-empty)
								bool field_in_range = false;
								if( std_index.qwBaseOffset <= std::numeric_limits<uint64_t>::max() - idx->dwFieldOffset )
								{
									uint64_t field_off = std_index.qwBaseOffset + idx->dwFieldOffset;
									dml_index.u64_field_offset = field_off;
									field_in_range =
										field_off > frame_off &&
										field_off < frame_off + (uint64_t)frame_size;
								}
								dml_index.field_valid = field_in_range;
								if( !field_in_range )
									log( "Warning: 2FIELD cut point outside its frame" );
							}
							else
							{
								avilib::AVISTDINDEX_ENTRY *idx = (avilib::AVISTDINDEX_ENTRY *)p;
								p += entry_bytes;

								if( std_index.qwBaseOffset > std::numeric_limits<uint64_t>::max() - idx->dwOffset ){
									delete [] p0; return false;
								}
								uint64_t frame_off = std_index.qwBaseOffset + idx->dwOffset;
								raw_size = idx->dwSize;

								dml_index.i64_offset = (int64_t)frame_off;
								dml_index.u32_size = raw_size & 0x7FFFFFFFu;
								dml_index.u32_flags = ( raw_size & 0x80000000u ) ? 0u : AVIIF_KEYFRAME;
								dml_index.field_valid = false;

								if( frame_off > m_fileSize ||
								    dml_index.u32_size > m_fileSize - frame_off ){
									log( "Error: index entry points past end of file" );
									delete [] p0; return false;
								}
							}

							odml_frameIdxs[stream_idx].push_back(dml_index);
						}
						delete [] p0;
					}
				}
				_f.clear();
			} // each superindex entry
			m_superIndex[stream_idx] = super_index;
			_f.clear();
			_f.seekg(superindex_end,ifstream::beg);
		}
		else if( *(uint32_t *)tag == (uint32_t)'prpv' ){
			// this does nothing and has never been tested.
			_f.read( (char *)&size, 4 );
			VIDEO_PROP_HEADER vprop_header;
			_f.read( (char *)&vprop_header, std::min((size_t)size,sizeof(VIDEO_PROP_HEADER)) );
			VIDEO_PROP_HEADER::VIDEO_FIELD_DESC *p_field_desc = (VIDEO_PROP_HEADER::VIDEO_FIELD_DESC *)malloc(sizeof(VIDEO_PROP_HEADER::VIDEO_FIELD_DESC)*vprop_header.nbFieldPerFrame);
			_f.read((char *)p_field_desc, vprop_header.nbFieldPerFrame*sizeof(VIDEO_PROP_HEADER::VIDEO_FIELD_DESC));
			free( p_field_desc );
		}
		else if( *(uint32_t *)tag == ( uint32_t )'tadT'/* Adobe Premiere Timecode */ ){
			continue;
		}
		else
		{
			_f.read( (char *)&size, 4 );
			_f.seekg(size,ifstream::cur);
			// FIXME: check size is smaller than current parent element's size
		}
	}

	if( !odml_frameIdxs.empty() ){
		m_frameIdxs.swap(odml_frameIdxs);
		log( "using OpenDML index" );
	}

	_f.clear();
	_f.seekg(0,ifstream::beg);

	if( m_moviOffs.empty() )
		return false;
	
	return true;
}
#if defined(__GNUG__)
#pragma GCC diagnostic pop
#endif



int32_t avilib::AviReader::read_frame( uint32_t idx, uint32_t stream, void *p_data )
{
	char tag_size[8];
	DMLINDEX *p_aviIndex;

	if( idx >= m_frameIdxs[stream].size() )
		return false;

	p_aviIndex = &m_frameIdxs[stream][idx];

	if( !p_aviIndex->u32_size )
		return true;

	_f.clear();

	// OpenDML indexes hold absolute payload offsets: read the frame directly
	// without the legacy chunk-tag probe / movi relocation dance.
	if( p_aviIndex->absolute )
	{
		_f.seekg( (std::streampos)p_aviIndex->i64_offset, ifstream::beg );
		return (int32_t)_f.read( (char *)p_data, p_aviIndex->u32_size ).gcount();
	}

	uint64_t ui64_moviOffset = 0;
	if( m_useMovieOffset )
		goto skip_search;

	// try without offset
	_f.seekg(p_aviIndex->i64_offset,ifstream::beg);
	_f.read( tag_size, 8 );
	if( p_aviIndex->dwChunkId._ != *((uint32_t *)tag_size) ){
		// try with offset
skip_search:
		ui64_moviOffset = m_moviOffs[0];
		_f.clear();
		_f.seekg(p_aviIndex->i64_offset+ui64_moviOffset,ifstream::beg);
		_f.read( (char *)tag_size, 8 );
		m_useMovieOffset = p_aviIndex->dwChunkId._ == *((uint32_t *)tag_size);
		if( !m_useMovieOffset ){
			_f.clear();
			_f.seekg(p_aviIndex->i64_offset,ifstream::beg); // probably no chunk header.
		}
	}

	return (int32_t)_f.read( (char *)p_data, p_aviIndex->u32_size ).gcount();
}

int32_t avilib::AviReader::read_field( uint32_t idx, uint32_t stream, uint32_t field, void *p_data, uint32_t capacity )
{
	auto it = m_frameIdxs.find( stream );
	if( it == m_frameIdxs.end() || idx >= it->second.size() )
		return AVILIB_ERR_ARG;
	if( field > 1u || !p_data )
		return AVILIB_ERR_ARG;

	const DMLINDEX &entry = it->second[idx];

	// a plain (idx1 or 2-DWORD OpenDML) index has no per-field boundary
	if( !entry.field_entry )
		return AVILIB_ERR_UNSUPPORTED;
	// malformed cut point: refuse rather than borrow neighbour bytes
	if( !entry.field_valid )
		return AVILIB_ERR_RANGE;

	uint64_t frame_off = (uint64_t)entry.i64_offset;
	uint32_t frame_size = entry.u32_size;
	uint32_t cut = (uint32_t)( entry.u64_field_offset - frame_off );
	if( cut == 0u || cut >= frame_size )
		return AVILIB_ERR_RANGE;

	uint32_t need = ( field == 0u ) ? cut : ( frame_size - cut );
	uint64_t pay_off = ( field == 0u ) ? frame_off : entry.u64_field_offset;

	// report the required size without touching the caller's buffer
	if( capacity < need )
		return - (int32_t)need;

	_f.clear();
	_f.seekg( (std::streampos)pay_off, ifstream::beg );
	std::streamsize got = _f.read( (char *)p_data, need ).gcount();
	if( got != (std::streamsize)need )
		return AVILIB_ERR_RANGE;

	return (int32_t)need;
}

bool avilib::AviReader::isFieldStream( uint32_t stream, bool &is_field )
{
	auto it = m_fieldStreams.find( stream );
	is_field = it != m_fieldStreams.end() && it->second;
	return true;
}

bool avilib::AviReader::close()
{
	if( _f.bad() ) return false;
	
	_f.close();
	
	return true;
}

bool avilib::AviReader::getSize( int32_t &width, int32_t &height )
{
	if( _f.bad() ) return false;
	
	width = m_avimHeader.dwWidth;
	height = m_avimHeader.dwHeight;
	return true;
}

bool avilib::AviReader::getFrameRate( double &rateHz )
{
	if( _f.bad() ) return false;

	rateHz = 1000000. / m_avimHeader.dwMicroSecPerFrame;
	return true;
}

bool avilib::AviReader::getFormat( uint32_t stream, avilib_BITMAPINFO &bm_info )
{
	if( _f.bad() ) return false;

	memcpy( &bm_info, &m_bitmapInfo, sizeof(avilib_BITMAPINFO) );
	return true;
}

bool avilib::AviReader::getFormat( uint32_t stream, avilib_WAVEFORMATEX &wav_info )
{
	if( _f.bad() ) return false;

	memcpy( &wav_info, &m_waveformat, sizeof(avilib_WAVEFORMATEX) );
	return true;
}

bool avilib::AviReader::getFrameCount( uint32_t stream, uint32_t &count )
{
	if( _f.bad() ) return false;
	count = (uint32_t)m_frameIdxs[stream].size();

	return true;
}
bool avilib::AviReader::getCodec( uint32_t stream, uint32_t &codec )
{
	if( _f.bad() ) return false;

	if( stream == (uint32_t)m_videoStreamIdx )
		codec = (uint32_t)m_bitmapInfo.biCompression._;
	else
		codec = (uint32_t)m_waveformat.wFormatTag;
	return true;
}
bool avilib::AviReader::getStreamCount( uint32_t &count )
{
	if( _f.bad() ) return false;

	count = (uint32_t)m_frameIdxs.size();
	return true;
}
bool avilib::AviReader::getAllocSize( uint32_t stream, uint32_t &size )
{
	if( _f.bad() ) return false;

	size = 0;
	for( const DMLINDEX &dmlIdx : m_frameIdxs[stream] )
		size = std::max( size, dmlIdx.u32_size );
	size = std::max( size, stream == (uint32_t)m_videoStreamIdx ? m_bitmapInfo.biSizeImage
					: m_avisHeader[stream].dwSuggestedBufferSize );
	return true;
}
bool avilib::AviReader::getStreamType( uint32_t stream, avilib_streamtype_t &type )
{
	if( _f.bad() ) return false;

	type = (uint32_t)m_videoStreamIdx == stream ? avilib_Video : avilib_Audio;
	return true;
}



