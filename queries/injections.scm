((comment) @injection.content
  (#set! injection.language "comment"))

; In-stream data has no language of its own: what it holds depends on the
; program being run. Shell scripts for BPXBATCH and friends are recognizable by
; the DD name.
((dd_statement
  name: (name) @_name
  data: (instream_data) @injection.content)
  (#match? @_name "^(.*\\.)?STDIN$")
  (#set! injection.language "bash"))
