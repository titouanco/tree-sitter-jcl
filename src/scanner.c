// External scanner for JCL.
//
// JCL is made of 80-column cards. Columns are numbered from 0 here, so column
// 71 is what the IBM manuals call column 72: the first one past the statement.

#include "tree_sitter/alloc.h"
#include "tree_sitter/parser.h"

#include <string.h>
#include <wctype.h>

#define END_COLUMN 71           // first column that is not part of a statement
#define STRING_RESUME_COLUMN 15 // where a continued quoted string goes on
#define MAX_DELIMITER 18
#define MAX_SYMBOL_NAME 8

// Order must match `externals` in grammar.js.
enum TokenType {
  STATEMENT_START,
  CONTINUATION_START,
  NULL_START,
  JES2_START,
  COMMENT,
  DELIMITER,
  INSTREAM_DATA,
  BLANK_LINES,
  BLANK,
  NEWLINE,
  COMMENT_NEWLINE,
  INLINE_COMMENT,
  REST_OF_CARD,
  SEQUENCE_FIELD,
  NAME,
  COMMA,
  COMMA_CONTINUED,
  COMMA_ALONE,
  PARAMETER_NAME,
  DLM_NAME,
  DLM_VALUE,
  WORD,
  NUMBER,
  ASTERISK,
  BACKWARD_REFERENCE,
  TEMPORARY_DATASET,
  SYMBOL_START,
  SYMBOL_NAME,
  SYMBOL_END,
  SYMBOL_SUBSTRING,
  STRING_CONTENT,
  ESCAPED_QUOTE,
  STRING_CONTINUATION,
  INSTREAM_STAR,
  INSTREAM_DATA_KEYWORD,
  XMIT,
  OPEN_PAREN,
  CLOSE_PAREN,
  EQUALS,
  QUOTE,
  CONDITION_NAME,
  AND,
  OR,
  NOT,
  COMPARISON_OPERATOR,
  THEN,
  OPC_START,
  OPC_START_INSTREAM,
  OPC_CONTINUATION,
  OPC_COMMA_CONTINUED,
  OPC_NAME,
  OPC_NAME_BARE,
  OPC_NAME_SETFORM,
  OPC_NAME_SETVAR,
  OPC_COMP,
  OPC_LITERAL,
  OPC_OPERATOR,
  OPC_TERM,
  ARITHMETIC_OPERATOR,
  OPC_FORMAT,
  ERROR_SENTINEL,
};

// What ends the in-stream data announced by the current statement.
enum InstreamMode {
  MODE_NONE,
  MODE_STAR, // DD *: a card starting with /* or //
  MODE_DATA, // DD DATA, both XMIT statements: a card starting with /*
};

typedef struct {
  uint8_t mode;
  bool column_72_set; // the current card has a nonblank in column 72
  // Column where the last token ended. Not used for scanning: tree-sitter only
  // reuses a token if the state before it is unchanged, so this makes it scan
  // the rest of a card again when an edit has shifted it.
  uint8_t end_column;
  uint8_t delimiter_length;
  // DLM= value. It replaces /*, but as in JES2, // still ends DD * data.
  int32_t delimiter[MAX_DELIMITER];
} Scanner;

// ---- helpers ----

static inline void advance(TSLexer *lexer) { lexer->advance(lexer, false); }
static inline void skip(TSLexer *lexer) { lexer->advance(lexer, true); }

static inline bool is_blank(int32_t c) { return c == ' ' || c == '\t'; }

static inline bool at_line_end(TSLexer *lexer) {
  return lexer->eof(lexer) || lexer->lookahead == '\n' || lexer->lookahead == '\r';
}

// Is there nothing left of the statement on this card?
static inline bool at_card_end(TSLexer *lexer, uint32_t column) {
  return column >= END_COLUMN || at_line_end(lexer);
}

static void advance_newline(TSLexer *lexer) {
  if (lexer->lookahead == '\r') advance(lexer);
  if (lexer->lookahead == '\n') advance(lexer);
}

static void advance_line(TSLexer *lexer) {
  while (!at_line_end(lexer)) advance(lexer);
  advance_newline(lexer);
}

// Letters, digits and national characters ($ # @, shown as $ £ à in the French
// code pages and § in the German one).
static inline bool is_name_char(int32_t c) {
  return iswalnum((wint_t)c) || c == '$' || c == '#' || c == '@' || c == 0xA3 || c == 0xA7 || c == 0xE0;
}

static inline bool is_symbol_start(int32_t c) {
  return is_name_char(c) && !(c >= '0' && c <= '9');
}

static inline bool is_word_char(int32_t c) {
  switch (c) {
    case ' ': case '\t': case '\r': case '\n': case 0:
    case ',': case '(': case ')': case '\'': case '&': case '=':
      return false;
    default:
      return true;
  }
}

static void mark_end(Scanner *scanner, TSLexer *lexer) {
  lexer->mark_end(lexer);
  uint32_t column = lexer->get_column(lexer);
  scanner->end_column = column > END_COLUMN ? END_COLUMN + 1 : (uint8_t)column;
}

static inline bool accept(TSLexer *lexer, enum TokenType type) {
  lexer->result_symbol = type;
  return true;
}

static inline bool accept_here(Scanner *scanner, TSLexer *lexer, enum TokenType type) {
  mark_end(scanner, lexer);
  return accept(lexer, type);
}

static void reset_instream(Scanner *scanner) {
  scanner->mode = MODE_NONE;
  scanner->delimiter_length = 0;
}

// Positioned after a `//`: is the card a continuation, i.e. a blank in column 3
// followed by some text?
static bool continuation_follows(TSLexer *lexer) {
  if (!is_blank(lexer->lookahead)) return false;
  uint32_t column = 2;
  while (column < END_COLUMN && is_blank(lexer->lookahead)) {
    advance(lexer);
    column++;
  }
  return !at_card_end(lexer, column);
}

// Positioned at the start of a card. Comment cards may be interleaved.
static bool next_card_continues(TSLexer *lexer) {
  while (lexer->lookahead == '/') {
    advance(lexer);
    if (lexer->lookahead != '/') return false;
    advance(lexer);
    if (lexer->lookahead != '*') return continuation_follows(lexer);
    advance_line(lexer);
  }
  return false;
}

// ---- start of a card ----

enum Card {
  CARD_OTHER,
  CARD_SLASH_STAR,       // /*
  CARD_STATEMENT,        // //
  CARD_COMMENT,          // //*
  CARD_OPC_DIRECTIVE,    // //*%OPC and a known directive
  CARD_OPC_CONTINUATION, // //*%OPC and some other text
};

// Which token a directive name is, or ERROR_SENTINEL if it is unknown.
static enum TokenType opc_name_type(const char *name) {
  static const char *const NAMES[] = {"BEGIN", "END", "FETCH", "RECOVER", "SEARCH", "TABLE"};
  if (strcmp(name, "SCAN") == 0 || strcmp(name, "NOP") == 0) return OPC_NAME_BARE;
  if (strcmp(name, "SETFORM") == 0) return OPC_NAME_SETFORM;
  if (strcmp(name, "SETVAR") == 0) return OPC_NAME_SETVAR;
  for (unsigned i = 0; i < sizeof(NAMES) / sizeof(NAMES[0]); i++) {
    if (strcmp(name, NAMES[i]) == 0) return OPC_NAME;
  }
  return ERROR_SENTINEL;
}

static enum TokenType read_opc_name(TSLexer *lexer) {
  char name[9] = "";
  unsigned length = 0;
  while (is_name_char(lexer->lookahead)) {
    if (length < sizeof(name) - 1) {
      name[length] = lexer->lookahead < 0x80 ? (char)lexer->lookahead : '?';
      name[length + 1] = 0;
    }
    length++;
    advance(lexer);
  }
  bool ended = at_line_end(lexer) || is_blank(lexer->lookahead) || lexer->lookahead == ',';
  return ended && length < sizeof(name) ? opc_name_type(name) : ERROR_SENTINEL;
}

// Reads just enough of a card to tell what it is. With `mark`, the end of the
// token is put after the characters that identify the card.
static enum Card read_card(Scanner *scanner, TSLexer *lexer, bool slash_read, bool mark) {
  if (!slash_read) {
    if (lexer->lookahead != '/') return CARD_OTHER;
    advance(lexer);
  }
  if (lexer->lookahead == '*') {
    advance(lexer);
    if (mark) mark_end(scanner, lexer);
    return CARD_SLASH_STAR;
  }
  if (lexer->lookahead != '/') return CARD_OTHER;
  advance(lexer);
  if (mark) mark_end(scanner, lexer);
  if (lexer->lookahead != '*') return CARD_STATEMENT;
  advance(lexer);

  // The scheduler turns the % into > once it has processed a directive.
  if (lexer->lookahead != '%' && lexer->lookahead != '>') return CARD_COMMENT;
  advance(lexer);
  for (const char *c = "OPC"; *c; c++) {
    if (lexer->lookahead != *c) return CARD_COMMENT;
    advance(lexer);
  }
  if (!is_blank(lexer->lookahead)) return CARD_COMMENT;
  if (mark) mark_end(scanner, lexer);
  while (is_blank(lexer->lookahead)) advance(lexer);
  if (at_line_end(lexer)) return CARD_COMMENT;
  return read_opc_name(lexer) == ERROR_SENTINEL ? CARD_OPC_CONTINUATION : CARD_OPC_DIRECTIVE;
}

// Positioned on a directive card met where in-stream data is expected: does the
// data go on after it? Otherwise the directive belongs to what comes next.
//
// The token before the directive calls this as well, ignoring the result. The
// answer decides where the statement ends, and tree-sitter only parses it again
// after an edit further down if one of its own tokens has looked that far.
static bool data_follows_directive(Scanner *scanner, TSLexer *lexer) {
  if (scanner->mode == MODE_DATA) return true;
  while (true) {
    advance_line(lexer);
    if (lexer->eof(lexer)) return false;
    switch (read_card(scanner, lexer, false, false)) {
      case CARD_OPC_DIRECTIVE:
      case CARD_OPC_CONTINUATION:
        break;
      case CARD_SLASH_STAR:
        return scanner->delimiter_length > 0 || !is_symbol_start(lexer->lookahead);
      case CARD_OTHER:
        return true;
      default:
        return false;
    }
  }
}

static bool scan_data_end(Scanner *scanner, TSLexer *lexer, const bool *valid, bool only_blanks) {
  // Stray blank lines are not worth a generated SYSIN.
  if (only_blanks && scanner->mode == MODE_NONE && scanner->delimiter_length == 0 && valid[BLANK_LINES]) {
    return accept(lexer, BLANK_LINES);
  }
  return accept(lexer, INSTREAM_DATA);
}

// Consume cards up to the one that ends the data. If that is the very first
// one, returns false and sets *card for the caller to go on with it.
static bool scan_instream_data(Scanner *scanner, TSLexer *lexer, const bool *valid, enum Card *card) {
  bool has_data = false;
  bool only_blanks = true;
  *card = CARD_OTHER;

  while (!lexer->eof(lexer)) {
    // Nothing is consumed yet on this card: the token may end here.
    mark_end(scanner, lexer);

    uint8_t matched = 0;
    while (matched < scanner->delimiter_length && lexer->lookahead == scanner->delimiter[matched]) {
      advance(lexer);
      matched++;
    }
    if (matched > 0 && matched == scanner->delimiter_length) {
      if (has_data) return accept(lexer, INSTREAM_DATA);
      reset_instream(scanner);
      return accept_here(scanner, lexer, DELIMITER);
    }

    bool slash_read = matched == 1 && scanner->delimiter[0] == '/';
    if (slash_read || (matched == 0 && lexer->lookahead == '/')) {
      enum Card kind = read_card(scanner, lexer, slash_read, !has_data);
      bool ends;
      switch (kind) {
        case CARD_OTHER: ends = false; break;
        case CARD_SLASH_STAR: ends = scanner->delimiter_length == 0; break;
        case CARD_OPC_DIRECTIVE: ends = true; break;
        default: ends = scanner->mode != MODE_DATA; break;
      }
      if (ends) {
        if (has_data) {
          if (kind == CARD_OPC_DIRECTIVE) data_follows_directive(scanner, lexer);
          return scan_data_end(scanner, lexer, valid, only_blanks);
        }
        *card = kind;
        return false;
      }
      only_blanks = false;
    } else if (matched > 0) {
      only_blanks = false;
    }

    while (!at_line_end(lexer)) {
      // 0x1A is the end-of-file mark left by some file transfers.
      if (!is_blank(lexer->lookahead) && lexer->lookahead != 0x1A) only_blanks = false;
      advance(lexer);
    }
    advance_newline(lexer);
    has_data = true;
    if (lexer->eof(lexer)) mark_end(scanner, lexer);
  }

  return has_data && scan_data_end(scanner, lexer, valid, only_blanks);
}

static bool scan_card_start(Scanner *scanner, TSLexer *lexer, const bool *valid, bool recovering) {
  enum Card card;
  if (valid[INSTREAM_DATA] && !recovering) {
    if (scan_instream_data(scanner, lexer, valid, &card)) return true;
  } else {
    card = read_card(scanner, lexer, false, true);
  }

  switch (card) {
    case CARD_OTHER:
      return false;

    case CARD_SLASH_STAR: {
      enum TokenType type = is_symbol_start(lexer->lookahead) && valid[JES2_START] ? JES2_START : DELIMITER;
      if (!valid[type]) return false;
      reset_instream(scanner);
      return accept(lexer, type);
    }

    case CARD_OPC_DIRECTIVE:
      if (valid[OPC_START_INSTREAM] && !recovering && data_follows_directive(scanner, lexer)) {
        return accept(lexer, OPC_START_INSTREAM);
      }
      if (!valid[OPC_START]) return false;
      reset_instream(scanner);
      return accept(lexer, OPC_START);

    case CARD_OPC_CONTINUATION:
      if (valid[OPC_CONTINUATION] && !recovering) return accept(lexer, OPC_CONTINUATION);
      // fall through
    case CARD_COMMENT:
      if (!valid[COMMENT]) return false;
      while (!at_line_end(lexer)) advance(lexer);
      reset_instream(scanner);
      return accept_here(scanner, lexer, COMMENT);

    case CARD_STATEMENT:
      break;
  }

  if (!is_blank(lexer->lookahead) && !at_line_end(lexer)) {
    if (!valid[STATEMENT_START]) return false;
    reset_instream(scanner);
    return accept(lexer, STATEMENT_START);
  }

  bool has_text = continuation_follows(lexer);
  if (has_text && valid[CONTINUATION_START] && !recovering) return accept(lexer, CONTINUATION_START);
  if (has_text ? !valid[STATEMENT_START] : !valid[NULL_START]) return false;
  reset_instream(scanner);
  return accept(lexer, has_text ? STATEMENT_START : NULL_START);
}

// ---- blanks and ends of cards ----

static bool scan_newline(Scanner *scanner, TSLexer *lexer, const bool *valid, bool recovering) {
  if (lexer->eof(lexer)) {
    scanner->column_72_set = false;
    return valid[NEWLINE] && !recovering && accept_here(scanner, lexer, NEWLINE);
  }
  advance_newline(lexer);
  mark_end(scanner, lexer);
  bool continued = scanner->column_72_set;
  scanner->column_72_set = false;
  if (!recovering) {
    enum Card next = read_card(scanner, lexer, false, false);
    if (next == CARD_OPC_DIRECTIVE) data_follows_directive(scanner, lexer);
    if (next == CARD_STATEMENT && continued && valid[COMMENT_NEWLINE] && continuation_follows(lexer)) {
      return accept(lexer, COMMENT_NEWLINE);
    }
  }
  return valid[NEWLINE] && accept(lexer, NEWLINE);
}

// Handles every token that can start with a blank, and whatever lies past
// column 71.
static bool scan_blank(Scanner *scanner, TSLexer *lexer, const bool *valid, uint32_t column, bool recovering) {
  bool had_blank = false;

  if (valid[BLANK]) {
    // The blanks are the token itself, unless they turn out to end the card.
    while (column < END_COLUMN && is_blank(lexer->lookahead)) {
      advance(lexer);
      column++;
      had_blank = true;
    }
    if (had_blank && !at_card_end(lexer, column)) return accept_here(scanner, lexer, BLANK);
  } else {
    while (column < END_COLUMN && is_blank(lexer->lookahead)) {
      skip(lexer);
      column++;
      had_blank = true;
    }
  }

  if (!at_card_end(lexer, column)) {
    bool rest = valid[REST_OF_CARD];
    if (!rest && !(had_blank && valid[INLINE_COMMENT])) return false;
    while (!at_card_end(lexer, column)) {
      bool blank = is_blank(lexer->lookahead);
      advance(lexer);
      column++;
      if (!blank) mark_end(scanner, lexer);
    }
    return accept(lexer, rest ? REST_OF_CARD : INLINE_COMMENT);
  }

  // Columns 72-80.
  if (column == END_COLUMN && !at_line_end(lexer) && !is_blank(lexer->lookahead)) {
    scanner->column_72_set = true;
  }
  while (is_blank(lexer->lookahead)) skip(lexer);
  if (at_line_end(lexer)) return scan_newline(scanner, lexer, valid, recovering);

  if (!valid[SEQUENCE_FIELD]) return false;
  while (!at_line_end(lexer)) {
    bool blank = is_blank(lexer->lookahead);
    advance(lexer);
    if (!blank) mark_end(scanner, lexer);
  }
  return accept(lexer, SEQUENCE_FIELD);
}

// ---- quoted strings ----

static bool scan_string(Scanner *scanner, TSLexer *lexer, const bool *valid, uint32_t column) {
  // The string is still open at the end of the card. Trailing blanks may have
  // been stripped, so a short line counts as a full one.
  if (at_card_end(lexer, column)) {
    if (!valid[STRING_CONTINUATION]) return false;
    advance_line(lexer);
    if (lexer->lookahead != '/') return false;
    advance(lexer);
    if (lexer->lookahead != '/') return false;
    advance(lexer);
    if (!is_blank(lexer->lookahead)) return false;
    column = 2;
    while (column < STRING_RESUME_COLUMN && is_blank(lexer->lookahead)) {
      advance(lexer);
      column++;
    }
    return accept_here(scanner, lexer, STRING_CONTINUATION);
  }

  if (lexer->lookahead == '\'') {
    advance(lexer);
    column++;
    mark_end(scanner, lexer);
    if (column >= END_COLUMN || lexer->lookahead != '\'') return accept(lexer, QUOTE); // closing quote
    advance(lexer);
    return accept_here(scanner, lexer, ESCAPED_QUOTE);
  }

  bool has_content = false;
  while (!at_card_end(lexer, column) && lexer->lookahead != '\'') {
    if (lexer->lookahead == '&') {
      mark_end(scanner, lexer);
      advance(lexer);
      column++;
      if (is_symbol_start(lexer->lookahead) && column < END_COLUMN) {
        if (has_content) return accept(lexer, STRING_CONTENT);
        return accept_here(scanner, lexer, SYMBOL_START);
      }
      if (lexer->lookahead == '&' && column < END_COLUMN) { // && stands for &
        advance(lexer);
        column++;
      }
    } else {
      advance(lexer);
      column++;
    }
    has_content = true;
  }
  return accept_here(scanner, lexer, STRING_CONTENT);
}

// ---- parameter field ----

static bool scan_comma(Scanner *scanner, TSLexer *lexer, const bool *valid, uint32_t column) {
  advance(lexer);
  column++;
  mark_end(scanner, lexer);
  if (!at_card_end(lexer, column) && !is_blank(lexer->lookahead)) {
    return valid[COMMA] && accept(lexer, COMMA);
  }
  advance_line(lexer);
  if (valid[OPC_COMMA_CONTINUED]) {
    return read_card(scanner, lexer, false, false) == CARD_OPC_CONTINUATION && accept(lexer, OPC_COMMA_CONTINUED);
  }
  if (next_card_continues(lexer)) return valid[COMMA_CONTINUED] && accept(lexer, COMMA_CONTINUED);
  return valid[COMMA_ALONE] && accept(lexer, COMMA_ALONE);
}

static bool scan_ampersand(Scanner *scanner, TSLexer *lexer, const bool *valid) {
  advance(lexer);
  if (lexer->lookahead == '&') {
    if (!valid[TEMPORARY_DATASET]) return false;
    advance(lexer);
    // &&&SYM is && followed by a symbol.
    while (is_name_char(lexer->lookahead)) advance(lexer);
    return accept_here(scanner, lexer, TEMPORARY_DATASET);
  }
  if (!valid[SYMBOL_START] || !is_symbol_start(lexer->lookahead)) return false;
  return accept_here(scanner, lexer, SYMBOL_START);
}

static bool scan_symbol_name(Scanner *scanner, TSLexer *lexer, uint32_t column) {
  int length = 0;
  while (length < MAX_SYMBOL_NAME && column < END_COLUMN && is_name_char(lexer->lookahead)) {
    advance(lexer);
    column++;
    length++;
  }
  return length > 0 && accept_here(scanner, lexer, SYMBOL_NAME);
}

// &SYSNAME(1:2), as opposed to &LIB(MEMBER) or to text within a string
static bool scan_symbol_substring(Scanner *scanner, TSLexer *lexer, const bool *valid) {
  enum TokenType otherwise = valid[STRING_CONTENT] ? STRING_CONTENT : OPEN_PAREN;
  bool has_colon = false;
  advance(lexer);
  mark_end(scanner, lexer);
  while (iswdigit((wint_t)lexer->lookahead) || lexer->lookahead == '-' || lexer->lookahead == ':') {
    if (lexer->lookahead == ':') has_colon = true;
    advance(lexer);
  }
  if (!has_colon || lexer->lookahead != ')') return valid[otherwise] && accept(lexer, otherwise);
  advance(lexer);
  return accept_here(scanner, lexer, SYMBOL_SUBSTRING);
}

static bool scan_dlm_value(Scanner *scanner, TSLexer *lexer, uint32_t column) {
  bool quoted = lexer->lookahead == '\'';
  bool closed = !quoted;
  uint8_t length = 0;
  if (quoted) {
    advance(lexer);
    column++;
  }
  while (!at_card_end(lexer, column) && length < MAX_DELIMITER) {
    int32_t c = lexer->lookahead;
    if (!quoted && (is_blank(c) || c == ',' || c == ')')) break;
    advance(lexer);
    column++;
    if (quoted && (c == '\'' || c == '&')) {
      // Both are doubled inside quotes.
      if (lexer->lookahead == c && column < END_COLUMN) {
        advance(lexer);
        column++;
      } else if (c == '\'') {
        closed = true;
        break;
      }
    }
    scanner->delimiter[length++] = c;
  }
  if (quoted && !closed && lexer->lookahead == '\'' && column < END_COLUMN) {
    advance(lexer);
    closed = true;
  }
  if (length == 0 || !closed) return false;
  // A single character is invalid, and JES2 then keeps the default delimiter.
  scanner->delimiter_length = length > 1 ? length : 0;
  return accept_here(scanner, lexer, DLM_VALUE);
}

static bool scan_word(Scanner *scanner, TSLexer *lexer, const bool *valid, uint32_t column) {
  int32_t prefix[4] = {0}; // enough to recognize the few words that matter
  uint32_t length = 0;
  uint32_t digits = 0;
  bool is_backward_reference = false;

  while (column < END_COLUMN && !lexer->eof(lexer) && is_word_char(lexer->lookahead)) {
    int32_t c = lexer->lookahead;
    if (length < 4) prefix[length] = c;
    if (length == 1 && prefix[0] == '*' && c == '.') is_backward_reference = true;
    if (c >= '0' && c <= '9') digits++;
    advance(lexer);
    column++;
    length++;
  }
  if (length == 0) return false;
  mark_end(scanner, lexer);

  int32_t next = column < END_COLUMN ? lexer->lookahead : 0;

  if (next == '=') {
    bool is_dlm = length == 3 && prefix[0] == 'D' && prefix[1] == 'L' && prefix[2] == 'M';
    if (is_dlm && valid[DLM_NAME]) return accept(lexer, DLM_NAME);
    bool is_comp = length == 4 && prefix[0] == 'C' && prefix[1] == 'O' && prefix[2] == 'M' && prefix[3] == 'P';
    if (is_comp && valid[OPC_COMP]) return accept(lexer, OPC_COMP);
    if (valid[PARAMETER_NAME]) return accept(lexer, PARAMETER_NAME);
  }

  if (valid[INSTREAM_STAR] && length == 1 && prefix[0] == '*') {
    scanner->mode = MODE_STAR;
    return accept(lexer, INSTREAM_STAR);
  }
  if (valid[INSTREAM_DATA_KEYWORD] && length == 4 && prefix[0] == 'D' && prefix[1] == 'A' && prefix[2] == 'T' &&
      prefix[3] == 'A') {
    scanner->mode = MODE_DATA;
    return accept(lexer, INSTREAM_DATA_KEYWORD);
  }

  if (!valid[WORD]) return false;
  if (length == 1 && prefix[0] == '*') return accept(lexer, ASTERISK);
  if (is_backward_reference) return accept(lexer, BACKWARD_REFERENCE);
  uint32_t sign = prefix[0] == '+' || prefix[0] == '-';
  if (digits > 0 && digits + sign == length) return accept(lexer, NUMBER);
  return accept(lexer, WORD);
}

static bool scan_name(Scanner *scanner, TSLexer *lexer, uint32_t column) {
  bool has_name = false;
  while (column < END_COLUMN && !lexer->eof(lexer) && is_word_char(lexer->lookahead)) {
    advance(lexer);
    column++;
    has_name = true;
  }
  return has_name && accept_here(scanner, lexer, NAME);
}

static bool scan_xmit(Scanner *scanner, TSLexer *lexer) {
  for (const char *c = "XMIT"; *c; c++) {
    if (lexer->lookahead != *c) return false;
    advance(lexer);
  }
  if (!is_blank(lexer->lookahead)) return false;
  scanner->mode = MODE_DATA;
  return accept_here(scanner, lexer, XMIT);
}

// ---- IF conditions ----

static inline bool is_not_sign(int32_t c) { return c == 0xAC || c == '^' || c == '!'; }
static inline bool is_comparison_char(int32_t c) { return c == '=' || c == '<' || c == '>'; }

// Reads a word into `word`, cut to `size`, and returns its full length.
static uint32_t read_condition_word(TSLexer *lexer, uint32_t column, char *word, uint32_t size) {
  uint32_t length = 0;
  while (column < END_COLUMN && (is_name_char(lexer->lookahead) || lexer->lookahead == '.' || lexer->lookahead == '_')) {
    if (length + 1 < size) {
      word[length] = lexer->lookahead < 0x80 ? (char)lexer->lookahead : '?';
      word[length + 1] = 0;
    }
    advance(lexer);
    column++;
    length++;
  }
  return length;
}

static bool scan_condition_operand(Scanner *scanner, TSLexer *lexer, const bool *valid, uint32_t column) {
  if (is_not_sign(lexer->lookahead)) {
    advance(lexer);
    return valid[NOT] && accept_here(scanner, lexer, NOT);
  }
  bool is_number = iswdigit((wint_t)lexer->lookahead);
  char word[8] = "";
  if (read_condition_word(lexer, column, word, sizeof(word)) == 0) return false;
  if (is_number) return accept_here(scanner, lexer, NUMBER);
  if (strcmp(word, "NOT") == 0) return valid[NOT] && accept_here(scanner, lexer, NOT);
  if (strcmp(word, "AND") == 0 || strcmp(word, "OR") == 0 || strcmp(word, "THEN") == 0) return false;
  return accept_here(scanner, lexer, CONDITION_NAME);
}

static bool scan_condition_operator(Scanner *scanner, TSLexer *lexer, const bool *valid, uint32_t column) {
  int32_t first = lexer->lookahead;

  if (is_comparison_char(first) || is_not_sign(first)) {
    advance(lexer);
    if (is_not_sign(first) && !is_comparison_char(lexer->lookahead)) {
      // X'4F', the or sign, is displayed as ! in the French code pages.
      return first == '!' && valid[OR] && accept_here(scanner, lexer, OR);
    }
    if (is_not_sign(first) || (first != '=' && lexer->lookahead == '=')) advance(lexer);
    return valid[COMPARISON_OPERATOR] && accept_here(scanner, lexer, COMPARISON_OPERATOR);
  }
  if (first == '&' || first == '|') {
    enum TokenType type = first == '&' ? AND : OR;
    advance(lexer);
    return valid[type] && accept_here(scanner, lexer, type);
  }

  static const struct {
    const char *word;
    enum TokenType type;
  } OPERATORS[] = {
    {"AND", AND},
    {"OR", OR},
    {"THEN", THEN},
    {"EQ", COMPARISON_OPERATOR},
    {"NE", COMPARISON_OPERATOR},
    {"GT", COMPARISON_OPERATOR},
    {"LT", COMPARISON_OPERATOR},
    {"GE", COMPARISON_OPERATOR},
    {"LE", COMPARISON_OPERATOR},
    {"NG", COMPARISON_OPERATOR},
    {"NL", COMPARISON_OPERATOR},
  };
  char word[8] = "";
  read_condition_word(lexer, column, word, sizeof(word));
  for (unsigned i = 0; i < sizeof(OPERATORS) / sizeof(OPERATORS[0]); i++) {
    if (strcmp(word, OPERATORS[i].word) == 0) {
      return valid[OPERATORS[i].type] && accept_here(scanner, lexer, OPERATORS[i].type);
    }
  }
  return false;
}

// ---- scheduler directives ----

static bool is_opc_operator(const char *word) {
  static const char *const OPERATORS[] = {"EQ", "NE", "GT", "GE", "LT", "LE"};
  for (unsigned i = 0; i < sizeof(OPERATORS) / sizeof(OPERATORS[0]); i++) {
    if (strcmp(word, OPERATORS[i]) == 0) return true;
  }
  return false;
}

// The left side of a comparison, or its operator: ABC.EQ.1 is ABC, .EQ. and 1.
static bool scan_opc_comparand(Scanner *scanner, TSLexer *lexer, const bool *valid, uint32_t column) {
  char segment[3] = "";    // text since the last period, cut to 2 characters
  uint32_t segment_length = 0;
  bool after_period = false;
  bool period_is_first = false;
  bool has_text = false;

  while (column < END_COLUMN && !lexer->eof(lexer) && is_word_char(lexer->lookahead)) {
    if (lexer->lookahead == '.') {
      if (after_period && segment_length == 2 && is_opc_operator(segment)) {
        // The token was marked to end before the operator's first period.
        if (!period_is_first) return valid[OPC_LITERAL] && accept(lexer, OPC_LITERAL);
        advance(lexer);
        return valid[OPC_OPERATOR] && accept_here(scanner, lexer, OPC_OPERATOR);
      }
      mark_end(scanner, lexer);
      after_period = true;
      period_is_first = !has_text;
      segment_length = 0;
    } else {
      if (segment_length < 2) {
        segment[segment_length] = lexer->lookahead < 0x80 ? (char)lexer->lookahead : '?';
        segment[segment_length + 1] = 0;
      }
      segment_length++;
    }
    has_text = true;
    advance(lexer);
    column++;
  }
  return has_text && valid[OPC_LITERAL] && accept_here(scanner, lexer, OPC_LITERAL);
}

static bool scan_opc_term(Scanner *scanner, TSLexer *lexer, uint32_t column) {
  if (lexer->lookahead == '+' || lexer->lookahead == '-') {
    advance(lexer);
    return accept_here(scanner, lexer, ARITHMETIC_OPERATOR);
  }
  bool has_text = false;
  bool is_number = true;
  while (column < END_COLUMN && !lexer->eof(lexer) && is_word_char(lexer->lookahead) && lexer->lookahead != '+' &&
         lexer->lookahead != '-') {
    if (!iswdigit((wint_t)lexer->lookahead)) is_number = false;
    has_text = true;
    advance(lexer);
    column++;
  }
  return has_text && accept_here(scanner, lexer, is_number ? NUMBER : OPC_TERM);
}

// Free text up to the closing parenthesis, blanks included.
static bool scan_opc_format(Scanner *scanner, TSLexer *lexer, uint32_t column) {
  bool has_text = false;
  while (!at_card_end(lexer, column) && lexer->lookahead != ')') {
    advance(lexer);
    column++;
    has_text = true;
  }
  return has_text && accept_here(scanner, lexer, OPC_FORMAT);
}

static bool scan_opc_name(Scanner *scanner, TSLexer *lexer, const bool *valid) {
  enum TokenType type = read_opc_name(lexer);
  return type != ERROR_SENTINEL && valid[type] && accept_here(scanner, lexer, type);
}

static bool scan_punctuation(Scanner *scanner, TSLexer *lexer, const bool *valid) {
  enum TokenType type;
  switch (lexer->lookahead) {
    case '(': type = OPEN_PAREN; break;
    case ')': type = CLOSE_PAREN; break;
    case '=': type = EQUALS; break;
    case '\'': type = QUOTE; break;
    default: return false;
  }
  if (!valid[type]) return false;
  advance(lexer);
  return accept_here(scanner, lexer, type);
}

// ---- entry points ----

static bool scan(Scanner *scanner, TSLexer *lexer, const bool *valid) {
  bool recovering = valid[ERROR_SENTINEL];
  uint32_t column = lexer->get_column(lexer);

  // While recovering, only look for the end of the card and the next one, so
  // that an error stays confined to its statement.
  if (recovering) {
    if (column == 0 && scan_card_start(scanner, lexer, valid, true)) return true;
    if (column > 0 && (at_card_end(lexer, column) || is_blank(lexer->lookahead))) {
      return scan_blank(scanner, lexer, valid, column, true);
    }
    return false;
  }

  bool card_start = valid[STATEMENT_START] || valid[CONTINUATION_START] || valid[COMMENT] || valid[INSTREAM_DATA] ||
                    valid[OPC_CONTINUATION];
  if (column == 0 && card_start) return scan_card_start(scanner, lexer, valid, false);

  if (valid[STRING_CONTENT]) {
    // Right after a symbol, its terminator comes first.
    if (valid[SYMBOL_END] && column < END_COLUMN) {
      if (lexer->lookahead == '.') {
        advance(lexer);
        return accept_here(scanner, lexer, SYMBOL_END);
      }
      if (valid[SYMBOL_SUBSTRING] && lexer->lookahead == '(') {
        return scan_symbol_substring(scanner, lexer, valid);
      }
    }
    return scan_string(scanner, lexer, valid, column);
  }

  if (valid[OPC_FORMAT] && column < END_COLUMN) return scan_opc_format(scanner, lexer, column);

  if (at_card_end(lexer, column) || is_blank(lexer->lookahead) || valid[REST_OF_CARD]) {
    return scan_blank(scanner, lexer, valid, column, false);
  }

  if (valid[SYMBOL_NAME]) return scan_symbol_name(scanner, lexer, column);
  if (valid[SYMBOL_END] && lexer->lookahead == '.') {
    advance(lexer);
    return accept_here(scanner, lexer, SYMBOL_END);
  }
  if (valid[SYMBOL_SUBSTRING] && lexer->lookahead == '(') return scan_symbol_substring(scanner, lexer, valid);
  if (valid[NAME]) return scan_name(scanner, lexer, column);
  if (valid[XMIT]) return scan_xmit(scanner, lexer);
  if (valid[DLM_VALUE]) return scan_dlm_value(scanner, lexer, column);
  if (scan_punctuation(scanner, lexer, valid)) return true;
  if (valid[OPC_NAME]) return scan_opc_name(scanner, lexer, valid);
  if ((valid[OPC_LITERAL] || valid[OPC_OPERATOR]) && lexer->lookahead != '&') {
    return scan_opc_comparand(scanner, lexer, valid, column);
  }
  if (valid[OPC_TERM] && lexer->lookahead != '&') return scan_opc_term(scanner, lexer, column);
  if (valid[CONDITION_NAME] && lexer->lookahead != '&') return scan_condition_operand(scanner, lexer, valid, column);
  if (valid[COMPARISON_OPERATOR]) return scan_condition_operator(scanner, lexer, valid, column);
  if (lexer->lookahead == ',') return scan_comma(scanner, lexer, valid, column);
  if (lexer->lookahead == '&') return scan_ampersand(scanner, lexer, valid);
  if (valid[WORD] || valid[PARAMETER_NAME] || valid[DLM_NAME]) return scan_word(scanner, lexer, valid, column);
  return false;
}

void *tree_sitter_jcl_external_scanner_create(void) { return ts_calloc(1, sizeof(Scanner)); }

void tree_sitter_jcl_external_scanner_destroy(void *payload) { ts_free(payload); }

unsigned tree_sitter_jcl_external_scanner_serialize(void *payload, char *buffer) {
  Scanner *scanner = payload;
  unsigned size = 0;
  buffer[size++] = (char)scanner->mode;
  buffer[size++] = (char)scanner->column_72_set;
  buffer[size++] = (char)scanner->end_column;
  buffer[size++] = (char)scanner->delimiter_length;
  unsigned bytes = scanner->delimiter_length * sizeof(int32_t);
  memcpy(buffer + size, scanner->delimiter, bytes);
  return size + bytes;
}

void tree_sitter_jcl_external_scanner_deserialize(void *payload, const char *buffer, unsigned length) {
  Scanner *scanner = payload;
  memset(scanner, 0, sizeof(Scanner));
  if (length < 4) return;
  scanner->mode = (uint8_t)buffer[0];
  scanner->column_72_set = buffer[1] != 0;
  scanner->end_column = (uint8_t)buffer[2];
  scanner->delimiter_length = (uint8_t)buffer[3];
  memcpy(scanner->delimiter, buffer + 4, scanner->delimiter_length * sizeof(int32_t));
}

bool tree_sitter_jcl_external_scanner_scan(void *payload, TSLexer *lexer, const bool *valid_symbols) {
  return scan(payload, lexer, valid_symbols);
}
