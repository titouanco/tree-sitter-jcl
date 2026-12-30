; Comments and everything the system ignores
[
  (comment)
  (inline_comment)
  (sequence_field)
] @comment

; Statement structure
"//" @punctuation.special
"/*" @punctuation.special
(delimiter) @punctuation.special
(name) @label

[
  "JOB" "EXEC" "DD" "PROC" "PEND" "SET" "INCLUDE" "JCLLIB" "OUTPUT" "EXPORT"
  "NOTIFY" "SCHEDULE" "CNTL" "ENDCNTL" "COMMAND" "XMIT" "JOBGROUP" "ENDGROUP"
  "GJOB" "JOBSET" "ENDSET" "SJOB" "BEFORE" "AFTER" "CONCURRENT"
  "IF" "THEN" "ELSE" "ENDIF"
] @keyword

(command_name) @function.builtin
(jes2_operation) @keyword.directive
(jes2_parameters) @string.special

; Parameters. Later patterns take precedence.
(word) @constant
(number) @number
(asterisk) @constant.builtin
"DATA" @constant.builtin
(backward_reference) @variable.builtin
(temporary_dataset) @string.special
(delimiter_value) @string.special
(parameter_name) @property

(keyword_parameter
  name: (parameter_name) @_name
  value: (word) @string.special
  (#any-of? @_name "DSN" "DSNAME"))

(keyword_parameter
  name: (parameter_name) @_name
  value: (word) @function
  (#eq? @_name "PGM"))

; EXEC PROCNAME
(exec_statement
  parameters: (parameters . (word) @function))

(symbol "&" @punctuation.special)
(symbol_name) @variable
(symbol_substring) @number

(string) @string
(escaped_quote) @string.escape

; IF conditions
(condition_name) @variable
((condition_name) @constant.builtin
  (#any-of? @constant.builtin "TRUE" "FALSE"))
((condition_name) @variable.builtin
  (#match? @variable.builtin "^(.*\\.)?(RC|ABEND|ABENDCC|RUN)$"))

; Job scheduler directives (//*%OPC)
(opc_marker) @keyword.directive
(opc_directive_name) @keyword.directive
(opc_operator) @keyword.operator
(arithmetic_operator) @operator
(opc_format) @string.special
(opc_function name: (word) @function.builtin)

(logical_operator) @keyword.operator
(comparison_operator) @operator
"=" @operator

["(" ")"] @punctuation.bracket
["," "."] @punctuation.delimiter
