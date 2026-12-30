(job_statement
  name: (name) @name
  "JOB" @context) @item

(proc_statement
  name: (name) @name
  "PROC" @context) @item

(exec_statement
  name: (name) @name
  "EXEC" @context
  parameters: (parameters
    .
    [
      (word)
      (keyword_parameter)
    ] @context)) @item

(dd_statement
  name: (name) @name
  "DD" @context) @item
