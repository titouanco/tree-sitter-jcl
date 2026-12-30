/**
 * @file z/OS JCL grammar for tree-sitter
 * @license MIT
 *
 * JCL is a card format: columns 1-2 identify the statement, a blank ends each
 * field, and columns 72-80 are not part of the statement. Hence:
 *   - there are no `extras`; blanks are explicit tokens
 *   - everything that depends on columns lives in src/scanner.c. That includes
 *     plain punctuation: see `end_column` there.
 */

/// <reference types="tree-sitter-cli/dsl" />
// @ts-check

// AND and OR have the same priority and are evaluated from left to right.
const PREC = { logical: 1, compare: 2, not: 3 };

/** Operators that take an ordinary parameter field and need no special syntax. */
const SIMPLE_STATEMENTS = {
  job_statement: 'JOB',
  exec_statement: 'EXEC',
  proc_statement: 'PROC',
  set_statement: 'SET',
  include_statement: 'INCLUDE',
  jcllib_statement: 'JCLLIB',
  output_statement: 'OUTPUT',
  export_statement: 'EXPORT',
  notify_statement: 'NOTIFY',
  schedule_statement: 'SCHEDULE',
  cntl_statement: 'CNTL',
  command_statement: 'COMMAND',
  jobgroup_statement: 'JOBGROUP',
  gjob_statement: 'GJOB',
  jobset_statement: 'JOBSET',
  sjob_statement: 'SJOB',
  before_statement: 'BEFORE',
  after_statement: 'AFTER',
  concurrent_statement: 'CONCURRENT',
};

/** Operators without a parameter field: what follows the blank is a comment. */
const BARE_STATEMENTS = {
  else_statement: 'ELSE',
  endif_statement: 'ENDIF',
  pend_statement: 'PEND',
  endcntl_statement: 'ENDCNTL',
  endgroup_statement: 'ENDGROUP',
  endset_statement: 'ENDSET',
};

const open = $ => alias($._open_paren, '(');
const close = $ => alias($._close_paren, ')');
const equals = $ => alias($._equals, '=');
const quote = $ => alias($._quote, '\'');

/** `//name` and the blanks before the operator. */
const start = $ => seq(alias($._statement_start, '//'), optional(field('name', $.name)), $._blank);

export default grammar({
  name: 'jcl',

  // Order must match `enum TokenType` in src/scanner.c.
  externals: $ => [
    $._statement_start,
    $._continuation_start,
    $._null_start,
    $._jes2_start,
    $.comment,
    $.delimiter,
    $.instream_data,
    $._blank_lines,
    $._blank,
    $._newline,
    $._comment_newline, // newline after a comment continued through column 72
    $.inline_comment,
    $._rest_of_card,
    $.sequence_field,
    $.name,
    $._comma,
    $._comma_continued, // comma ending a card whose field goes on on the next one
    $._comma_alone, // comma ending the field: "no parameters, comment follows"
    $.parameter_name,
    $._dlm_name,
    $._dlm_value,
    $.word,
    $.number,
    $.asterisk,
    $.backward_reference,
    $.temporary_dataset,
    $._symbol_start,
    $.symbol_name,
    $._symbol_end,
    $.symbol_substring,
    $.string_content,
    $.escaped_quote,
    $._string_continuation,
    $._instream_star,
    $._instream_data_keyword,
    $._xmit,
    $._open_paren,
    $._close_paren,
    $._equals,
    $._quote,
    $.condition_name,
    $._and,
    $._or,
    $._not,
    $.comparison_operator,
    $._then,
    $._opc_start,
    $._opc_start_instream, // directive among in-stream data, which goes on after it
    $._opc_continuation,
    $._opc_comma_continued,
    $._opc_name,
    $._opc_name_bare,
    $._opc_name_setform,
    $._opc_name_setvar,
    $._opc_comp,
    $._opc_literal,
    $.opc_operator,
    $._opc_term,
    $.arithmetic_operator,
    $.opc_format,
    $._error_sentinel,
  ],

  extras: _ => [],

  word: $ => $._identifier,

  supertypes: $ => [$.statement],

  inline: $ => [$._value],

  rules: {
    source_file: $ => repeat(choice($.statement, $._blank_lines)),

    statement: $ => choice(
      ...Object.keys(SIMPLE_STATEMENTS).map(name => $[name]),
      ...Object.keys(BARE_STATEMENTS).map(name => $[name]),
      $.dd_statement,
      $.if_statement,
      $.xmit_statement,
      $.operator_command,
      $.null_statement,
      $.comment_statement,
      $.opc_directive,
      $.delimiter_statement,
      $.jes2_statement,
      $.jes2_xmit_statement,
      $.implicit_sysin,
    ),

    ...Object.fromEntries(Object.entries(SIMPLE_STATEMENTS).map(([name, keyword]) => [
      name,
      $ => seq(
        start($),
        keyword,
        optional(seq($._blank, field('parameters', $.parameters))),
        $._end_of_statement,
      ),
    ])),

    ...Object.fromEntries(Object.entries(BARE_STATEMENTS).map(([name, keyword]) => [
      name,
      $ => seq(start($), keyword, $._end_of_statement),
    ])),

    dd_statement: $ => prec.right(seq(
      start($),
      'DD',
      choice(
        seq(
          optional(seq($._blank, field('parameters', $.parameters))),
          $._end_of_statement,
        ),
        seq(
          $._blank,
          field('parameters', alias($._instream_parameters, $.parameters)),
          $._end_of_statement,
          optional($._instream_body),
        ),
      ),
    )),

    // The records to transmit follow the statement, as after DD DATA.
    xmit_statement: $ => prec.right(seq(
      start($),
      alias($._xmit, 'XMIT'),
      $._blank,
      field('parameters', alias($._xmit_parameters, $.parameters)),
      $._end_of_statement,
      optional($._instream_body),
    )),

    _instream_body: $ => prec.right(choice(
      seq($._instream_part, repeat($._instream_part), optional($._closing_delimiter)),
      $._closing_delimiter,
    )),

    // Scheduler directives may select parts of the data.
    _instream_part: $ => choice(
      field('data', $.instream_data),
      alias($._instream_opc_directive, $.opc_directive),
    ),

    _closing_delimiter: $ => seq(field('delimiter', $.delimiter), $._after_delimiter),

    // Any other operator is taken as an MVS/JES command: // F CICS,'...'
    operator_command: $ => seq(
      start($),
      field('command', alias($._identifier, $.command_name)),
      optional(seq($._blank, field('parameters', $.parameters))),
      $._end_of_statement,
    ),

    null_statement: $ => seq(alias($._null_start, '//'), $._end_of_line),

    comment_statement: $ => seq($.comment, $._newline),

    delimiter_statement: $ => seq($.delimiter, $._after_delimiter),

    _after_delimiter: $ => seq(
      optional(alias($._rest_of_card, $.inline_comment)),
      $._end_of_line,
    ),

    jes2_statement: $ => seq(
      alias($._jes2_start, '/*'),
      field('operation', alias($._identifier, $.jes2_operation)),
      optional(field('parameters', alias($._rest_of_card, $.jes2_parameters))),
      $._end_of_line,
    ),

    // /*XMIT NODE.USER DLM=xx, followed by the records to transmit.
    jes2_xmit_statement: $ => prec.right(seq(
      alias($._jes2_start, '/*'),
      field('operation', alias($._xmit, $.jes2_operation)),
      $._blank,
      field('destination', $._value),
      optional(seq($._blank, alias($.dlm_parameter, $.keyword_parameter))),
      $._end_of_line,
      optional($._instream_body),
    )),

    // Records outside any DD * / DD DATA: the system generates //SYSIN DD *.
    implicit_sysin: $ => prec.right(seq(
      field('data', $.instream_data),
      repeat($._instream_part),
      optional($._closing_delimiter),
    )),

    // ---- ends of cards ----

    _end_of_line: $ => seq(optional($.sequence_field), $._newline),

    _end_of_statement: $ => seq(
      optional($.inline_comment),
      optional($.sequence_field),
      repeat(seq(
        $._comment_newline,
        alias($._continuation_start, '//'),
        $.inline_comment,
        optional($.sequence_field),
      )),
      $._newline,
    ),

    _next_card: $ => seq(
      $._end_of_line,
      repeat(choice($.comment_statement, $.opc_directive)),
      alias($._continuation_start, '//'),
      $._blank,
    ),

    // ---- parameter field ----

    parameters: $ => choice(
      $._parameter_sequence,
      alias($._comma_alone, ','),
    ),

    _parameter_sequence: $ => choice(
      seq($._parameter, repeat(seq($._separator, optional($._parameter)))),
      repeat1(seq($._separator, optional($._parameter))),
    ),

    _instream_parameters: $ => seq(
      field('instream', choice(
        alias($._instream_star, $.asterisk),
        alias($._instream_data_keyword, 'DATA'),
      )),
      repeat(seq($._separator, optional($._instream_parameter))),
    ),

    _xmit_parameters: $ => seq(
      $._instream_parameter,
      repeat(seq($._separator, optional($._instream_parameter))),
    ),

    _instream_parameter: $ => choice(
      alias($.dlm_parameter, $.keyword_parameter),
      $._parameter,
    ),

    dlm_parameter: $ => seq(
      field('name', alias($._dlm_name, $.parameter_name)),
      equals($),
      field('value', alias($._dlm_value, $.delimiter_value)),
    ),

    _separator: $ => choice(
      alias($._comma, ','),
      seq(alias($._comma_continued, ','), optional($.inline_comment), $._next_card),
    ),

    _parameter: $ => choice($.keyword_parameter, $._value),

    // The value may be a keyword parameter itself: VOL=SER=ABC123
    keyword_parameter: $ => prec.right(seq(
      field('name', $.parameter_name),
      equals($),
      optional(field('value', $._parameter)),
    )),

    _value: $ => choice(
      $.parameter_list,
      $._atom,
      $.concatenation,
      $.member_reference,
    ),

    parameter_list: $ => seq(open($), optional($._parameter_sequence), close($)),

    // Adjacent pieces forming one value: &HLQ..LOAD
    concatenation: $ => prec.right(seq($._atom, repeat1($._atom))),

    // DATA.SET(MEMBER), GDG.BASE(+1), &LIB(&MEM)
    member_reference: $ => seq(
      field('dataset', choice($._atom, $.concatenation)),
      open($),
      field('member', choice($._atom, $.concatenation)),
      close($),
    ),

    _atom: $ => choice(
      $.word,
      $.number,
      $.asterisk,
      $.backward_reference,
      $.temporary_dataset,
      $.symbol,
      $.string,
    ),

    symbol: $ => prec.right(seq(
      alias($._symbol_start, '&'),
      field('name', $.symbol_name),
      optional(field('substring', $.symbol_substring)),
      optional(alias($._symbol_end, '.')),
    )),

    string: $ => seq(
      quote($),
      repeat(choice(
        $.string_content,
        $.escaped_quote,
        $.symbol,
        $._string_continuation,
      )),
      quote($),
    ),

    // ---- IF ----

    if_statement: $ => seq(
      start($),
      'IF',
      $._gap,
      field('condition', $._expression),
      alias($._then, 'THEN'),
      $._end_of_statement,
    ),

    // Blanks inside a condition; it may be broken at any of them.
    _gap: $ => choice($._blank, $._next_card),

    _expression: $ => choice(
      $.binary_expression,
      $.not_expression,
      $.parenthesized_expression,
      $._operand,
    ),

    parenthesized_expression: $ => seq(
      open($), optional($._gap), $._expression, close($), optional($._gap),
    ),

    not_expression: $ => prec(PREC.not, seq(
      field('operator', alias($._not, $.logical_operator)),
      optional($._gap),
      field('operand', $._expression),
    )),

    binary_expression: $ => choice(
      ...[
        [PREC.logical, alias(choice($._and, $._or), $.logical_operator)],
        [PREC.compare, $.comparison_operator],
      ].map(([precedence, operator]) => prec.left(precedence, seq(
        field('left', $._expression),
        field('operator', operator),
        optional($._gap),
        field('right', $._expression),
      ))),
    ),

    _operand: $ => seq(
      choice(
        $.condition_name, // RC, STEP1.PROCSTEP.ABENDCC, S0C4
        $.number,
        $.symbol,
      ),
      optional($._gap),
    ),

    // ---- job scheduler directives: //*%OPC ... ----
    //
    // Comments for z/OS, but processed by IBM Z Workload Scheduler / HCL Workload
    // Automation for Z (formerly OPC, TWS) before it submits the job. Lines with
    // an unknown directive are ignored by the scheduler, and are comments here.

    opc_directive: $ => seq(alias($._opc_start, $.opc_marker), $._opc_body),

    _instream_opc_directive: $ => seq(alias($._opc_start_instream, $.opc_marker), $._opc_body),

    _opc_body: $ => seq(
      $._blank,
      choice(
        field('directive', alias($._opc_name_bare, $.opc_directive_name)), // SCAN, NOP
        seq(
          field('directive', alias($._opc_name, $.opc_directive_name)),
          optional(seq(
            choice($._blank, $._opc_separator),
            field('parameters', alias($._opc_parameters, $.parameters)),
          )),
        ),
        seq(
          field('directive', alias($._opc_name_setform, $.opc_directive_name)),
          $._blank,
          field('parameters', alias($._opc_setform_parameters, $.parameters)),
        ),
        seq(
          field('directive', alias($._opc_name_setvar, $.opc_directive_name)),
          $._blank,
          field('parameters', alias($._opc_setvar_parameters, $.parameters)),
        ),
      ),
      optional($.inline_comment),
      $._end_of_line,
    ),

    _opc_separator: $ => choice(
      alias($._comma, ','),
      seq(
        alias($._opc_comma_continued, ','),
        optional($.inline_comment),
        $._end_of_line,
        alias($._opc_continuation, $.opc_marker),
        $._blank,
      ),
    ),

    _opc_parameters: $ => seq(
      $._opc_parameter,
      repeat(seq($._opc_separator, $._opc_parameter)),
    ),

    _opc_parameter: $ => choice(
      alias($.opc_keyword_parameter, $.keyword_parameter),
      $.comp_parameter,
    ),

    opc_keyword_parameter: $ => seq(
      field('name', $.parameter_name),
      equals($),
      field('value', $._opc_value),
    ),

    _opc_value: $ => choice(
      $._atom,
      $.concatenation,
      alias($.opc_list, $.parameter_list),
    ),

    opc_list: $ => seq(
      open($),
      $._opc_value,
      repeat(seq($._opc_separator, $._opc_value)),
      close($),
    ),

    // COMP=(&A..EQ.1) or COMP=((&A..EQ.1),(&B..NE.(X,Y)))
    comp_parameter: $ => seq(
      field('name', alias($._opc_comp, $.parameter_name)),
      equals($),
      open($),
      choice(
        $.opc_comparison,
        seq($._opc_nested_comparison, repeat(seq($._opc_separator, $._opc_nested_comparison))),
      ),
      close($),
    ),

    _opc_nested_comparison: $ => seq(open($), $.opc_comparison, close($)),

    opc_comparison: $ => seq(
      field('left', choice(
        $._opc_comparand,
        alias($.opc_comparand_concatenation, $.concatenation),
      )),
      field('operator', $.opc_operator),
      field('right', $._opc_value),
    ),

    _opc_comparand: $ => choice(alias($._opc_literal, $.word), $.symbol),

    opc_comparand_concatenation: $ => seq($._opc_comparand, repeat1($._opc_comparand)),

    // SETFORM OCDATE=(YY/MM/DD)
    _opc_setform_parameters: $ => alias($.opc_setform_parameter, $.keyword_parameter),

    opc_setform_parameter: $ => seq(
      field('name', $.parameter_name),
      equals($),
      open($),
      field('value', $.opc_format),
      close($),
    ),

    // SETVAR TVAR=(OCDATE + 1CD), TVAR=SUBSTR(&X,1,2), TVAR=('&A &B')
    _opc_setvar_parameters: $ => seq(
      alias($.opc_setvar_parameter, $.keyword_parameter),
      repeat(seq($._opc_separator, alias($.opc_keyword_parameter, $.keyword_parameter))),
    ),

    opc_setvar_parameter: $ => seq(
      field('name', $.parameter_name),
      equals($),
      field('value', choice($.opc_expression, $.opc_function)),
    ),

    opc_expression: $ => seq(
      open($),
      repeat1(choice(
        alias($._opc_term, $.word),
        $.number,
        $.symbol,
        $.string,
        $.arithmetic_operator,
        $._blank,
      )),
      close($),
    ),

    opc_function: $ => seq(
      field('name', $.word),
      field('arguments', alias($.opc_list, $.parameter_list)),
    ),

    // £ and à are $-like national characters in the French code pages 297/1147.
    _identifier: _ => /[A-Za-z@#$£à§][A-Za-z0-9@#$£à§_]*/,
  },
});
