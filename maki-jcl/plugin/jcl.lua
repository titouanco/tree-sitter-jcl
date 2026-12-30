local EXTENSIONS = { jcl = true, jclproc = true }

maki.api.set_slot("index.languages", function(prev, file)
  local specs, err = prev(file)
  specs = specs or { err }
  if file.ext and EXTENSIONS[file.ext:lower()] then
    local ok, add_err = maki.treesitter.language.add("jcl")
    table.insert(specs, ok and require("jcl.spec") or add_err)
  end
  return specs
end)
