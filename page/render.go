package page

import (
	"bytes"
	"html/template"
	"io"
)

// HTML render some html with added template functions to support components. This
// passes the component state to be rendered.
//
// Template functions
// - "Event" takes an event string and scopes it for the component.
// - "RenderChild" renders the named scoped child component to safe HTML.
// - "HasChild" reports whether a scoped child with the local ID is mounted.
func HTML(layout string, c *Component) RenderFunc {
	t := template.Must(template.New("").Funcs(templateFuncs(c)).Parse(layout))
	return RenderFunc(func(w io.Writer) error {
		if err := t.Execute(w, c.State); err != nil {
			return err
		}
		return nil
	})
}

func templateFuncs(c *Component) template.FuncMap {
	return template.FuncMap{
		"Event":       c.Event,
		"HasChild":    c.HasChild,
		"RenderChild": c.RenderChildHTML,
	}
}

// HasChild reports whether the scoped child with the given local ID is mounted.
func (c *Component) HasChild(localID string) bool {
	return c.Child(localID) != nil
}

// RenderChildHTML renders the named scoped child and returns its HTML for use
// inside a template. A missing child renders nothing.
func (c *Component) RenderChildHTML(localID string) template.HTML {
	child := c.Child(localID)
	if child == nil {
		return ""
	}
	var buf bytes.Buffer
	if err := child.Render(&buf, child); err != nil {
		return template.HTML("<!-- child render error: " + template.HTMLEscapeString(err.Error()) + " -->")
	}
	return template.HTML(buf.String())
}

// RenderFunc a helper function to ease the rendering of nodes.
type RenderFunc func(io.Writer) error

// Render take a writer and render the func.
func (r RenderFunc) Render(w io.Writer) error {
	return r(w)
}

// Render wrap a component and provide a RenderFunc.
func Render(c *Component) RenderFunc {
	return RenderFunc(func(w io.Writer) error {
		return c.Render(w, c)
	})
}
