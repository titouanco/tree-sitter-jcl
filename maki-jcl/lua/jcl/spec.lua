-- JCL is a flat list of statements. The skeleton keeps their order, and puts
-- the DD statements and scheduler directives of a step under it.
return function(U)
  local MAX_LENGTH = 120

  -- Not part of a statement's text: comments, columns 73-80, and the // of
  -- continuation lines.
  local SKIPPED = {
    ["//"] = true,
    comment = true,
    comment_statement = true,
    inline_comment = true,
    sequence_field = true,
  }

  -- Not part of a DD statement's text either.
  local DATA = { instream_data = true, delimiter = true, opc_directive = true }

  -- Operators that need blanks around them
  local SPACED = { binary_expression = true, not_expression = true }

  -- Shown in order at the top level. Everything else, such as comments and
  -- delimiters, is left out.
  local SHOWN = {
    job_statement = true,
    proc_statement = true,
    pend_statement = true,
    set_statement = true,
    include_statement = true,
    jcllib_statement = true,
    if_statement = true,
    else_statement = true,
    endif_statement = true,
  }

  -- These end the DD statements of a step.
  local ENDS_STEP = {
    job_statement = true,
    proc_statement = true,
    pend_statement = true,
  }

  local function collect(node, source, out)
    local children = node:children()
    if SKIPPED[node:type()] then
      return
    elseif #children == 0 or node:type() == "string" then
      out[#out + 1] = (U.get_text(node, source):gsub("%s*\n//%s*", ""))
      return
    end
    for i, child in ipairs(children) do
      if i > 1 and SPACED[node:type()] then
        out[#out + 1] = " "
      end
      collect(child, source, out)
    end
  end

  local function flat(node, source)
    local out = {}
    collect(node, source, out)
    return table.concat(out)
  end

  -- "NAME OPERATION PARAMETERS" on one line
  local function describe(node, source)
    local words = {}
    for _, child in ipairs(node:children()) do
      if not DATA[child:type()] then
        local text = flat(child, source)
        if text:match("%S") then
          words[#words + 1] = text
        end
      end
    end
    return U.truncate(U.compact_ws(table.concat(words, " ")), MAX_LENGTH)
  end

  local function extract(source, root)
    local entries = {}
    local step

    local function add(node, text)
      local entry = U.new_entry(U.SECTION.Instruction, node, text)
      entries[#entries + 1] = entry
      return entry
    end

    local function add_to_step(node, text)
      if step then
        table.insert(step.children, U.ranged(text, U.format_range(U.line_start(node), U.line_end(node))))
        step.line_end = U.line_end(node)
      else
        add(node, text)
      end
    end

    for _, node in ipairs(root:children()) do
      local kind = node:type()
      if kind == "exec_statement" then
        step = add(node, describe(node, source))
      elseif kind == "dd_statement" or kind == "opc_directive" then
        add_to_step(node, describe(node, source))
      elseif kind == "implicit_sysin" then
        add_to_step(node, "SYSIN DD * (generated: data without a DD statement)")
      elseif SHOWN[kind] then
        if ENDS_STEP[kind] then
          step = nil
        end
        add(node, describe(node, source))
      end
    end
    return U.format_skeleton(entries, {}, nil, "")
  end

  return { version = 1, parser = "jcl", extract = extract }
end
