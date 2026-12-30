package tree_sitter_jcl_test

import (
	"testing"

	tree_sitter "github.com/tree-sitter/go-tree-sitter"
	tree_sitter_jcl "github.com/titouanco/tree-sitter-jcl-1/bindings/go"
)

func TestCanLoadGrammar(t *testing.T) {
	language := tree_sitter.NewLanguage(tree_sitter_jcl.Language())
	if language == nil {
		t.Errorf("Error loading JCL grammar")
	}
}
