
namespace avilib
{
	// One 2-field standard index record (AVI_INDEX_2FIELD, 3 DWORDs).
	struct FieldIndexEntry
	{
		DWORD dwOffset;       // frame payload start, relative to qwBaseOffset
		DWORD dwSize;         // whole frame size (bit 31 => non-keyframe)
		DWORD dwFieldOffset;  // second field payload start, relative to qwBaseOffset
	};

	class AviWriter : protected LoggingObject
	{
		typedef int32_t stream_id;

		std::ofstream _f;
		uint64_t pos_RIFFSize;
		uint64_t pos_moviListSize;
		std::streamoff pos_odmlExt;
		std::streamoff pos_1stMoviStart;
		std::streamoff pos_aviMainHeader;
		std::map<stream_id, std::streamoff> pos_odmlSuperIdx;
		std::map<stream_id, std::streamoff> pos_streamHeader;

		std::map<stream_id, avilib::AVISUPERINDEX> m_superIdxs;
		std::map<stream_id, std::vector<avilib::AVISTDINDEX>> m_stdIndexes;
		std::map<stream_id, std::map<int32_t, std::deque<avilib::AVISTDINDEX_ENTRY>>> m_stdIndexEntries;
		// 2-field counterparts, only used by field-mode video streams.
		std::map<stream_id, std::map<int32_t, std::deque<avilib::FieldIndexEntry>>> m_fieldIndexEntries;
		std::map<stream_id, avilib_streamtype_t> m_streamTypes;
		std::map<stream_id, bool> m_fieldMode;
		std::deque<avilib::AVIOLDINDEX> m_oldIndexEntries;

		avilib::AVIMAINHEADER m_avimHeader;
		std::map<int,avilib::AVISTREAMHEADER> m_avisHeaders;
		avilib::BITMAPINFO m_bitmapInfo;
		avilib::WAVEFORMATEXTENSIBLE m_waveFormat;


		bool m_openDML = true;
		bool m_opened = false;
		uint32_t m_videoStreamIdx = ~0u;
		uint32_t m_reservedFrames = 0;
		uint32_t m_RIFF_idx = 0;  // nth RIFF section (OpenDML)
		uint32_t m_RIFF_size = 0; // current RIFF size (OpenDML)
		uint32_t m_totalFrames = 0;
		// qwBaseOffset of the current standard index block, per stream
		std::map<stream_id, uint64_t> m_baseOffset;
		// configured section limit (open-time default is 1 GiB)
		uint64_t m_configuredMaxRIFFSize = 1000ULL*1000*1000;
		uint64_t m_currMaxRIFFSize = 1000ULL*1000*1000;

		void finish_old();
		void finish_avix();
		void reset();

		bool isFieldStream( stream_id s ) const;
		uint32_t entryLongs( stream_id s ) const;
		uint32_t entryBytes( stream_id s ) const;
		// maximum entries that fit one standard index block of this stream
		uint32_t stdIndexCapacity( stream_id s ) const;
		// bytes the next entry of this stream will add to its index block,
		// including the cost of opening a new block when the current one is full
		uint32_t nextIndexCost( stream_id s ) const;
		// make sure len payload bytes (plus chunk header, RIFF padding and the
		// required index bytes) fit the current section; starts a new AVIX
		// before writing when they do not. A frame is never split.
		bool ensureSectionSpace( stream_id s, uint32_t len );
		// make sure the current standard index block has room for one more
		// entry; open a new block (and move qwBaseOffset) before the frame
		// offset is computed when it does not
		void ensureIndexBlock( stream_id s );
		// append the per-stream standard index entry (plain or 2-field)
		bool appendIndexEntry( stream_id s, DWORD frameRelOff, DWORD frameSize,
		                       DWORD fieldRelOff, bool keyframe );
		bool write_chunk_internal( uint8_t stream_idx, const void *data, uint32_t len );

	public:
		AviWriter();
		virtual ~AviWriter();

		bool setVideoProperties( uint8_t stream_idx, int32_t width, int32_t height, uint32_t codec, uint32_t framesize, double rateHz );
		bool setAudioProperties( uint8_t stream_idx, int16_t format, int8_t channels, uint32_t samplesPerSecond, uint32_t avgBytesPerSecond, uint16_t bitsPerSample, uint16_t blockAlign );
		bool setFrameCount( uint8_t stream_idx, uint32_t count );

		bool open( const char *filename );
		bool write_frame( uint8_t stream_idx, void *data );
		bool write_data( uint8_t stream_idx, void *data, uint32_t len );
		bool write_fields( uint8_t stream_idx, const void *field0, uint32_t len0, const void *field1, uint32_t len1, bool keyframe );
		bool set_field_mode( uint8_t stream_idx, bool enabled );
		bool set_max_riff_size( uint32_t max_riff_size );
		bool close();
		bool openDML( bool yes );
	};

}


