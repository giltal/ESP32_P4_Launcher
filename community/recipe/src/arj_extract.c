/* Recipe PAPP2: read-only, allowlisted ARJ member extraction through launcher services. */
#include "arj_extract.h"
#include "arj_decoder.h"

#include <stdbool.h>
#include <limits.h>
#include <stdio.h>  /* SEEK_SET */
#include <string.h>

#define ARJ_HEADER_CAP 4096U
#define ARJ_IO_CAP 4096U
#define ARJ_MAX_SFX_PREFIX (1024U * 1024U)
#define ARJ_MAX_ENTRY_BYTES (512U * 1024U * 1024U)
#define ARJ_GARBLED_FLAG 0x01U
#define ARJ_MULTIVOLUME_FLAGS 0x0cU

long arj_origsize;
static long arj_compsize;
static uint32_t arj_crc;
uint16_t arj_bitbuf;

static const recipe_services_t *s_services;
static void *s_archive_handle;
static void *s_output_handle;
static uint8_t s_input_buffer[ARJ_IO_CAP];
static uint8_t s_header[ARJ_HEADER_CAP];
static size_t s_input_position;
static size_t s_input_length;
static uint64_t s_output_bytes;
static uint64_t s_expected_output;
static bool s_decoder_error;
static char s_error_text[128];

static uint16_t get_le16(const uint8_t *p)
{
  return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t get_le32(const uint8_t *p)
{
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
         ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void set_error(const char *message)
{
  s_decoder_error = true;
  if (message == NULL) message = "Invalid or damaged ARJ archive.";
  size_t i = 0;
  while (message[i] != '\0' && i + 1 < sizeof(s_error_text)) {
    s_error_text[i] = message[i];
    ++i;
  }
  s_error_text[i] = '\0';
}

static void copy_error(char *out, size_t cap)
{
  if (out == NULL || cap == 0) return;
  const char *message = s_error_text[0] ? s_error_text : "ARJ extraction failed.";
  size_t i = 0;
  while (message[i] != '\0' && i + 1 < cap) {
    out[i] = message[i];
    ++i;
  }
  out[i] = '\0';
}

static bool read_exact(void *file, void *buffer, size_t length)
{
  size_t done = 0;
  while (done < length) {
    const size_t received = s_services->file_read((uint8_t *)buffer + done, 1,
                                                   length - done, file);
    if (received == 0) return false;
    done += received;
  }
  return true;
}

static bool read_u16(void *file, uint16_t *value)
{
  uint8_t bytes[2];
  if (!read_exact(file, bytes, sizeof(bytes))) return false;
  *value = get_le16(bytes);
  return true;
}

static bool read_u32(void *file, uint32_t *value)
{
  uint8_t bytes[4];
  if (!read_exact(file, bytes, sizeof(bytes))) return false;
  *value = get_le32(bytes);
  return true;
}

static uint32_t crc32_update(uint32_t value, const uint8_t *bytes, size_t length)
{
  for (size_t i = 0; i < length; ++i) {
    value ^= bytes[i];
    for (unsigned bit = 0; bit < 8; ++bit)
      value = (value >> 1) ^ ((value & 1U) ? UINT32_C(0xedb88320) : 0U);
  }
  return value;
}

static bool equal_ci(const char *a, const char *b)
{
  if (a == NULL || b == NULL) return false;
  while (*a && *b) {
    char x = *a++, y = *b++;
    if (x >= 'A' && x <= 'Z') x = (char)(x + ('a' - 'A'));
    if (y >= 'A' && y <= 'Z') y = (char)(y + ('a' - 'A'));
    if (x != y) return false;
  }
  return *a == '\0' && *b == '\0';
}

static bool find_arj_signature(void *file, uint64_t file_size)
{
  uint8_t *buffer = s_input_buffer;
  const uint64_t limit = file_size < ARJ_MAX_SFX_PREFIX + 2U ? file_size : ARJ_MAX_SFX_PREFIX + 2U;
  if (s_services->file_seek(file, 0, SEEK_SET) != 0) return false;
  uint64_t position = 0;
  uint8_t previous = 0;
  bool have_previous = false;
  while (position < limit) {
    size_t request = ARJ_IO_CAP;
    if ((uint64_t)request > limit - position) request = (size_t)(limit - position);
    const size_t received = s_services->file_read(buffer, 1, request, file);
    if (received == 0) return false;
    for (size_t i = 0; i < received; ++i) {
      if (have_previous && previous == 0x60 && buffer[i] == 0xea) {
        const uint64_t signature = position + i - 1U;
        if (signature <= LONG_MAX && s_services->file_seek(file, (long)signature + 2L, SEEK_SET) == 0) {
          uint16_t candidate_size = 0;
          uint32_t candidate_crc = 0;
          uint8_t *candidate = s_header;
          if (read_u16(file, &candidate_size) && candidate_size >= 30U &&
              candidate_size <= ARJ_HEADER_CAP &&
              read_exact(file, candidate, candidate_size) && read_u32(file, &candidate_crc) && candidate[6] == 2U &&
              (crc32_update(UINT32_C(0xffffffff), candidate, candidate_size) ^ UINT32_C(0xffffffff)) == candidate_crc) {
            return s_services->file_seek(file, (long)signature, SEEK_SET) == 0;
          }
          const uint64_t resume = position + received;
          if (resume > LONG_MAX || s_services->file_seek(file, (long)resume, SEEK_SET) != 0) return false;
        }
      }
      previous = buffer[i];
      have_previous = true;
    }
    position += received;
  }
  return false;
}

static int find_mapping(const char *name, const recipe_arj_mapping_t *mappings,
                        size_t mapping_count)
{
  for (size_t i = 0; i < mapping_count; ++i)
    if (equal_ci(name, mappings[i].entry_name)) return (int)i;
  return -1;
}

static bool skip_bytes(void *file, uint32_t count)
{
  long position = s_services->file_tell(file);
  if (position < 0 || (uint64_t)position + count > (uint64_t)LONG_MAX) return false;
  return s_services->file_seek(file, position + (long)count, SEEK_SET) == 0;
}

static bool read_header(void *file, uint8_t *header, uint16_t *header_size,
                        bool *end_of_archive)
{
  uint16_t id;
  if (!read_u16(file, &id) || id != 0xea60U) return false;
  if (!read_u16(file, header_size)) return false;
  if (*header_size == 0) {
    *end_of_archive = true;
    return true;
  }
  if (*header_size > ARJ_HEADER_CAP || *header_size < 30U) return false;
  *end_of_archive = false;
  if (!read_exact(file, header, *header_size)) return false;
  uint32_t expected_crc;
  if (!read_u32(file, &expected_crc)) return false;
  const uint32_t actual_crc = crc32_update(UINT32_C(0xffffffff), header, *header_size) ^ UINT32_C(0xffffffff);
  return actual_crc == expected_crc;
}

static bool skip_extended_headers(void *file)
{
  for (;;) {
    uint16_t length;
    if (!read_u16(file, &length)) return false;
    if (length == 0) return true;
    if (length > ARJ_HEADER_CAP || !skip_bytes(file, (uint32_t)length + 4U)) return false;
  }
}

static bool output_write(const uint8_t *bytes, size_t length)
{
  if (s_decoder_error || length > s_expected_output - s_output_bytes) {
    set_error("ARJ entry expanded beyond its declared size.");
    return false;
  }
  size_t offset = 0;
  while (offset < length) {
    const size_t written = s_services->file_write(bytes + offset, 1, length - offset, s_output_handle);
    if (written == 0) {
      set_error("Could not write extracted game data to SD.");
      return false;
    }
    offset += written;
  }
  s_output_bytes += length;
  return true;
}

static bool copy_stored(uint32_t packed, uint32_t unpacked)
{
  uint8_t *buffer = s_input_buffer;
  if (packed != unpacked) return false;
  uint32_t done = 0;
  while (done < packed) {
    size_t amount = packed - done;
    if (amount > ARJ_IO_CAP) amount = ARJ_IO_CAP;
    if (!read_exact(s_archive_handle, buffer, amount) || !output_write(buffer, amount)) return false;
    arj_crc = crc32_update(arj_crc, buffer, amount);
    done += (uint32_t)amount;
  }
  return true;
}

static int read_packed_byte(void)
{
  if (s_input_position == s_input_length) {
    /* The reservoir accounts for the next byte before fetching it.
     * Restrict read-ahead to this entry so the next header stays unread. */
    if (arj_compsize < 0) {
      set_error("Compressed ARJ size became invalid.");
      return 0;
    }
    size_t request = sizeof(s_input_buffer);
    const uint64_t left = (uint64_t)arj_compsize + 1U;
    if (left < request) request = (size_t)left;
    s_input_length = request == 0 ? 0 :
      s_services->file_read(s_input_buffer, 1, request, s_archive_handle);
    s_input_position = 0;
    if (s_input_length == 0) {
      set_error("Unexpected end of compressed ARJ data.");
      return 0;
    }
  }
  return s_input_buffer[s_input_position++];
}

void *arj_malloc_msg(int size)
{
  if (size <= 0 || s_services->mem_alloc == NULL) return NULL;
  void *memory = s_services->mem_alloc((size_t)size);
  if (memory == NULL) set_error("Not enough memory for ARJ decompression.");
  return memory;
}

void arj_decoder_free(void *memory)
{
  if (memory != NULL && s_services != NULL && s_services->mem_free != NULL)
    s_services->mem_free(memory);
}

int arj_decoder_failed(void) { return s_decoder_error ? 1 : 0; }
void arj_error(char *message, char *argument)
{
  (void)argument;
  set_error(message);
}

/* MSB-first reservoir: zero-pad lookahead only, never consume padding.
 * There are at most 23 live bits, all arithmetic is explicitly unsigned. */
static uint32_t s_bits;
static unsigned s_nbits;
static void refresh_lookahead(void)
{
  while (s_nbits < 16 && arj_compsize > 0 && !s_decoder_error) {
    --arj_compsize;
    s_bits = (s_bits << 8) | (uint8_t)read_packed_byte();
    s_nbits += 8;
  }
  arj_bitbuf = (uint16_t)(s_nbits >= 16 ? s_bits >> (s_nbits - 16) : s_bits << (16 - s_nbits));
}
void arj_init_getbits(void)
{
  s_bits = 0; s_nbits = 0;
  refresh_lookahead();
}
void arj_fillbuf(int n)
{
  if (n < 0 || n > 16 || (unsigned)n > s_nbits) {
    set_error("Compressed ARJ bitstream ended early."); return;
  }
  s_nbits -= (unsigned)n;
  s_bits &= (UINT32_C(1) << s_nbits) - 1U;
  refresh_lookahead();
}
uint16_t arj_getbits(int n)
{
  if (n < 0 || n > 16) { set_error("Invalid ARJ bit count."); return 0; }
  uint16_t value = (uint16_t)((uint32_t)arj_bitbuf >> (16 - n));
  arj_fillbuf(n);
  return value;
}

void arj_fwrite_txt_crc(uint8_t *bytes, int length)
{
  if (length < 0 || s_decoder_error) return;
  arj_crc = crc32_update(arj_crc, bytes, (size_t)length);
  (void)output_write(bytes, (size_t)length);
}

static bool decode_member(uint8_t method, uint32_t packed, uint32_t unpacked,
                          uint32_t expected_crc)
{
  if (packed > LONG_MAX || unpacked > ARJ_MAX_ENTRY_BYTES) return false;
  arj_compsize = (long)packed;
  arj_origsize = (long)unpacked;
  arj_crc = UINT32_C(0xffffffff);
  s_output_bytes = 0;
  s_expected_output = unpacked;
  s_decoder_error = false;
  s_input_position = s_input_length = 0;
  if (method == 0) {
    if (!copy_stored(packed, unpacked)) return false;
  } else if (method >= 1 && method <= 3) {
    arj_decode();
  } else if (method == 4) {
    arj_decode_f();
  } else {
    set_error("This ARJ compression method is not supported.");
    return false;
  }
  return !s_decoder_error && s_output_bytes == unpacked &&
         (arj_crc ^ UINT32_C(0xffffffff)) == expected_crc;
}

static bool existing_crc_matches(const char *path, uint32_t bytes, uint32_t want_crc)
{
  void *f = s_services->file_open(path, "rb");
  if (!f) return false;
  uint32_t running = UINT32_MAX;
  while (bytes) {
    size_t n = bytes > ARJ_IO_CAP ? ARJ_IO_CAP : bytes;
    if (!read_exact(f, s_input_buffer, n)) break;
    running = crc32_update(running, s_input_buffer, n);
    bytes -= (uint32_t)n;
  }
  int closed = s_services->file_close(f);
  return !bytes && !closed && (running ^ UINT32_MAX) == want_crc;
}

int recipe_arj_extract(const recipe_services_t *services, const char *archive_path,
                       const recipe_arj_mapping_t *mappings, size_t mapping_count,
                       recipe_arj_progress_fn progress, void *progress_context,
                       char *error_out, size_t error_capacity)
{
  if (services == NULL || archive_path == NULL || mappings == NULL || mapping_count == 0 ||
      services->file_open == NULL || services->file_read == NULL ||
      services->file_write == NULL || services->file_seek == NULL ||
      services->file_tell == NULL || services->file_close == NULL ||
      services->file_stat == NULL || services->file_remove == NULL ||
      services->file_rename == NULL || services->mem_alloc == NULL || services->mem_free == NULL)
    return -1;
  s_services = services;
  s_decoder_error = false;
  s_error_text[0] = '\0';
  s_archive_handle = services->file_open(archive_path, "rb");
  if (s_archive_handle == NULL) {
    set_error("Could not open the staged SOW archive.");
    copy_error(error_out, error_capacity);
    return -1;
  }
  recipe_file_stat_t archive_stat = {0};
  if (services->file_stat(archive_path, &archive_stat) != 0 || archive_stat.is_dir || archive_stat.size < 8 ||
      archive_stat.size > (uint64_t)LONG_MAX ||
      !find_arj_signature(s_archive_handle, archive_stat.size)) {
    set_error("The selected file does not contain a supported ARJ archive.");
    services->file_close(s_archive_handle);
    copy_error(error_out, error_capacity);
    return -1;
  }

  unsigned completed = 0;
  bool extracted[64] = {false};
  if (mapping_count > sizeof(extracted) / sizeof(extracted[0])) {
    set_error("Recipe has too many ARJ output mappings.");
    services->file_close(s_archive_handle);
    copy_error(error_out, error_capacity);
    return -1;
  }
  uint8_t *header = s_header;
  unsigned entries_seen = 0;
  bool archive_ok = true;
  bool ended = false;
  while (!ended && entries_seen++ < 4096U) {
    uint16_t header_size = 0;
    if (!read_header(s_archive_handle, header, &header_size, &ended)) {
      set_error("An ARJ header is damaged or has an invalid CRC.");
      archive_ok = false;
      break;
    }
    if (ended) break;
    if (header[0] < 30U || header[0] > header_size) {
      set_error("ARJ entry header is malformed.");
      archive_ok = false;
      break;
    }
    const uint8_t flags = header[4];
    const uint8_t method = header[5];
    const uint8_t file_type = header[6];
    const uint32_t packed = get_le32(header + 12);
    const uint32_t unpacked = get_le32(header + 16);
    const uint32_t entry_crc = get_le32(header + 20);
    const char *entry_name = (const char *)(header + header[0]);
    const size_t name_room = header_size - header[0];
    bool name_terminated = false;
    for (size_t i = 0; i < name_room; ++i) if (entry_name[i] == '\0') { name_terminated = true; break; }
    if (!name_terminated || !skip_extended_headers(s_archive_handle)) {
      set_error("ARJ entry name or extended header is invalid.");
      archive_ok = false;
      break;
    }
    /* The archive main header uses offset 12 for modification time, not
     * compressed length. There is no member payload following it. */
    if (entries_seen == 1U) {
      if (file_type != 2U || (flags & (ARJ_GARBLED_FLAG | 0x04U))) {
        set_error("Not a supported single-volume clear ARJ archive."); archive_ok = false; break;
      }
      continue;
    }
    const int mapping_index = find_mapping(entry_name, mappings, mapping_count);
    const bool regular_file = file_type == 0 || file_type == 1;
    const long member_offset = services->file_tell(s_archive_handle);
    if (member_offset < 0 || (uint64_t)member_offset + packed > archive_stat.size) {
      set_error("ARJ member exceeds archive size."); archive_ok = false; break;
    }
    if (mapping_index < 0 || !regular_file) {
      if (!skip_bytes(s_archive_handle, packed)) {
        set_error("Could not seek past an unrelated ARJ entry.");
        archive_ok = false;
        break;
      }
      continue;
    }
    const recipe_arj_mapping_t *mapping = &mappings[mapping_index];
    const long data_start = services->file_tell(s_archive_handle);
    if (data_start < 0 || (uint64_t)data_start > archive_stat.size ||
        (uint64_t)packed > archive_stat.size - (uint64_t)data_start) {
      set_error("ARJ entry data extends past the end of the archive.");
      archive_ok = false;
      break;
    }
    recipe_file_stat_t target_stat = {0};
    if ((flags & (ARJ_GARBLED_FLAG | ARJ_MULTIVOLUME_FLAGS)) || method > 4 ||
        !unpacked || unpacked > ARJ_MAX_ENTRY_BYTES || !packed) {
      set_error("Unsupported protected, split, empty, oversized or nonstandard ARJ entry.");
      archive_ok = false; break;
    }
    if (extracted[mapping_index]) {
      set_error("Duplicate required ARJ member."); archive_ok = false; break;
    }
    if (services->file_stat(mapping->target_path, &target_stat) == 0) {
      if (target_stat.is_dir || target_stat.size != unpacked ||
          !existing_crc_matches(mapping->target_path, unpacked, entry_crc)) {
        set_error("An existing game file differs from the SOW member; it was kept.");
        archive_ok = false; break;
      }
      extracted[mapping_index] = true;
      if (progress != NULL) progress(progress_context, ++completed, mapping_count);
      if (!skip_bytes(s_archive_handle, packed)) {
        set_error("Could not seek past an existing ARJ output.");
        archive_ok = false;
        break;
      }
      continue;
    }
    char temp_path[320];
    size_t target_len = strlen(mapping->target_path);
    if (target_len + sizeof(".arj-tmp") > sizeof(temp_path)) {
      set_error("An ARJ output path is too long.");
      archive_ok = false;
      break;
    }
    memcpy(temp_path, mapping->target_path, target_len);
    memcpy(temp_path + target_len, ".arj-tmp", sizeof(".arj-tmp"));
    recipe_file_stat_t scratch_stat = {0};
    if (services->file_stat(temp_path, &scratch_stat) == 0) {
      set_error("A staging file already exists; it was not overwritten."); archive_ok = false; break;
    }
    s_output_handle = services->file_open(temp_path, "wbx");
    if (s_output_handle == NULL) {
      set_error("Could not create a temporary output file on SD.");
      archive_ok = false;
      break;
    }
    const bool decoded = decode_member(method, packed, unpacked, entry_crc);
    const bool positioned = services->file_seek(s_archive_handle,
        data_start + (long)packed, SEEK_SET) == 0;
    const int close_result = services->file_close(s_output_handle);
    s_output_handle = NULL;
    if (!decoded || !positioned || close_result != 0) {
      (void)services->file_remove(temp_path);
      if (!s_error_text[0]) set_error("An extracted ARJ file failed its size or CRC check.");
      archive_ok = false;
      break;
    }
    if (services->file_stat(mapping->target_path, &target_stat) == 0 ||
        services->file_rename(temp_path, mapping->target_path) != 0) {
      (void)services->file_remove(temp_path);
      set_error("Could not move verified game data into its SD folder.");
      archive_ok = false;
      break;
    }
    extracted[mapping_index] = true;
    if (progress != NULL) progress(progress_context, ++completed, mapping_count);
  }
  services->file_close(s_archive_handle);
  s_archive_handle = NULL;
  if (!ended && archive_ok) {
    set_error("ARJ archive has no valid end marker.");
    archive_ok = false;
  }
  if (archive_ok) {
    for (size_t i = 0; i < mapping_count; ++i) {
      if (!extracted[i]) {
        set_error("The SOW archive is missing a required Descent II game file.");
        archive_ok = false;
        break;
      }
    }
  }
  if (!archive_ok) copy_error(error_out, error_capacity);
  else if (error_out != NULL && error_capacity != 0) error_out[0] = '\0';
  return archive_ok ? 0 : -1;
}
