/**
 * Minimal, zero-dependency DOM mock for running the impress.js bundle under plain Node.
 *
 * It implements only the subset of the DOM API that the impress.js source and its default
 * plugins actually use. It is intentionally small and synchronous. Timers are captured into a
 * manual queue so tests can flush transitions with a fixed schedule.
 *
 * This is test infrastructure, not part of the library shipped to browsers.
 */

( function() {
    "use strict";

    // Errors thrown by individual event listeners. Browsers report these as uncaught exceptions
    // but still finish dispatching the event to the other listeners; the mock mirrors that.
    var eventErrors = [];

    // --- EventTarget -------------------------------------------------------

    function EventTarget() {
        this._listeners = {};
    }

    EventTarget.prototype.addEventListener = function( type, listener ) {
        if ( !this._listeners[ type ] ) {
            this._listeners[ type ] = [];
        }
        this._listeners[ type ].push( listener );
    };

    EventTarget.prototype.removeEventListener = function( type, listener ) {
        var list = this._listeners[ type ];
        if ( !list ) {
            return;
        }
        var idx = list.indexOf( listener );
        if ( idx >= 0 ) {
            list.splice( idx, 1 );
        }
    };

    EventTarget.prototype.dispatchEvent = function( event ) {
        var path = [];
        var node = this;
        while ( node ) {
            path.push( node );
            node = node.parentNode;
        }
        event.target = event.target || this;

        for ( var i = 0; i < path.length; i++ ) {
            if ( event._propagationStopped ) {
                break;
            }
            var current = path[ i ];
            event.currentTarget = current;
            var list = current._listeners[ event.type ];
            if ( list ) {
                var copy = list.slice();
                for ( var j = 0; j < copy.length; j++ ) {
                    if ( event._immediateStopped ) {
                        break;
                    }
                    try {
                        copy[ j ].call( current, event );
                    } catch ( err ) {

                        // Mirror browsers: a throwing listener is reported but dispatch continues.
                        eventErrors.push( err );
                    }
                }
            }
        }
        return !event.defaultPrevented;
    };

    // --- CustomEvent -------------------------------------------------------

    function MockCustomEvent() {
        this.type = "";
        this.bubbles = false;
        this.cancelable = false;
        this.detail = null;
        this.target = null;
        this.currentTarget = null;
        this.defaultPrevented = false;
        this._propagationStopped = false;
        this._immediateStopped = false;
    }

    MockCustomEvent.prototype.initCustomEvent = function( type, bubbles, cancelable, detail ) {
        this.type = type;
        this.bubbles = !!bubbles;
        this.cancelable = !!cancelable;
        this.detail = detail === undefined ? null : detail;
    };

    MockCustomEvent.prototype.preventDefault = function() {
        this.defaultPrevented = true;
    };

    MockCustomEvent.prototype.stopPropagation = function() {
        this._propagationStopped = true;
    };

    MockCustomEvent.prototype.stopImmediatePropagation = function() {
        this._propagationStopped = true;
        this._immediateStopped = true;
    };

    // --- ClassList ---------------------------------------------------------

    function ClassList( element ) {
        this._element = element;
        this._classes = [];
    }

    ClassList.prototype._sync = function() {
        this._element.setAttribute( "class", this._classes.join( " " ) );
    };

    ClassList.prototype.add = function() {
        for ( var i = 0; i < arguments.length; i++ ) {
            var name = arguments[ i ];
            if ( this._classes.indexOf( name ) < 0 ) {
                this._classes.push( name );
            }
        }
        this._sync();
    };

    ClassList.prototype.remove = function() {
        for ( var i = 0; i < arguments.length; i++ ) {
            var name = arguments[ i ];
            var idx = this._classes.indexOf( name );
            if ( idx >= 0 ) {
                this._classes.splice( idx, 1 );
            }
        }
        this._sync();
    };

    ClassList.prototype.contains = function( name ) {
        return this._classes.indexOf( name ) >= 0;
    };

    ClassList.prototype.toggle = function( name ) {
        if ( this.contains( name ) ) {
            this.remove( name );
            return false;
        }
        this.add( name );
        return true;
    };

    // --- dataset proxy -----------------------------------------------------

    function camelToKebab( name ) {
        return "data-" + name.replace( /[A-Z]/g, function( ch ) {
            return "-" + ch.toLowerCase();
        } );
    }

    function makeDataset( element ) {
        return new Proxy( {}, {
            get: function( _target, prop ) {
                if ( typeof prop !== "string" ) {
                    return undefined;
                }

                // A browser's dataset returns undefined for attributes that don't exist.
                if ( !element.hasAttribute( camelToKebab( prop ) ) ) {
                    return undefined;
                }
                return element.getAttribute( camelToKebab( prop ) );
            },
            set: function( _target, prop, value ) {
                element.setAttribute( camelToKebab( prop ), String( value ) );
                return true;
            },
            has: function( _target, prop ) {
                return element.hasAttribute( camelToKebab( prop ) );
            },
            deleteProperty: function( _target, prop ) {
                element.removeAttribute( camelToKebab( prop ) );
                return true;
            },
            ownKeys: function() {
                return element._attributes.keysArray()
                    .filter( function( name ) { return name.indexOf( "data-" ) === 0; } )
                    .map( function( name ) {
                        return name.substr( 5 ).replace( /-([a-z])/g, function( _m, ch ) {
                            return ch.toUpperCase();
                        } );
                    } );
            },
            getOwnPropertyDescriptor: function() {
                return { enumerable: true, configurable: true };
            }
        } );
    }

    // --- Attributes map ----------------------------------------------------

    function AttributeMap() {
        this._map = new Map();
    }

    AttributeMap.prototype.get = function( name ) {
        return this._map.has( name ) ? this._map.get( name ) : null;
    };
    AttributeMap.prototype.set = function( name, value ) {
        this._map.set( name, String( value ) );
    };
    AttributeMap.prototype.has = function( name ) {
        return this._map.has( name );
    };
    AttributeMap.prototype.remove = function( name ) {
        this._map.delete( name );
    };
    AttributeMap.prototype.keysArray = function() {
        return Array.from( this._map.keys() );
    };

    // --- Tiny HTML parser (only the tags the plugins put into innerHTML) ---

    var VOID_TAGS = { meta: true, br: true, img: true, input: true, link: true, hr: true };

    function decodeEntities( text ) {
        return String( text )
            .replace( /&quot;/g, "\"" )
            .replace( /&lt;/g, "<" )
            .replace( /&gt;/g, ">" )
            .replace( /&amp;/g, "&" );
    }

    function escapeAttr( text ) {
        return String( text )
            .replace( /&/g, "&amp;" )
            .replace( /"/g, "&quot;" )
            .replace( /</g, "&lt;" )
            .replace( />/g, "&gt;" );
    }

    function escapeText( text ) {
        return String( text )
            .replace( /&/g, "&amp;" )
            .replace( /</g, "&lt;" )
            .replace( />/g, "&gt;" );
    }

    function parseHTML( document, html ) {
        var fragment = document.createDocumentFragment();
        var stack = [ fragment ];
        var re = /<\s*(\/?)([a-zA-Z][a-zA-Z0-9-]*)((?:\s+[^\s=>\/]+(?:\s*=\s*(?:"[^"]*"|'[^']*'|[^\s>]+))?)*)\s*(\/?)>|([^<]+)/g;
        var match;
        while ( ( match = re.exec( html ) ) !== null ) {
            var isClose = match[ 1 ] === "/";
            var tag = match[ 2 ];
            var attrText = match[ 3 ] || "";
            var selfClose = match[ 4 ] === "/";
            var text = match[ 5 ];

            if ( text !== undefined ) {
                if ( text.trim() ) {
                    stack[ stack.length - 1 ]
                        .appendChild( document.createTextNode( decodeEntities( text ) ) );
                }
                continue;
            }

            tag = tag.toLowerCase();

            if ( isClose ) {
                for ( var k = stack.length - 1; k > 0; k-- ) {
                    if ( stack[ k ].tagName === tag.toUpperCase() ) {
                        stack.length = k;
                        break;
                    }
                }
                continue;
            }

            var el = document.createElement( tag );
            var attrRe = /([^\s=\/]+)(?:\s*=\s*(?:"([^"]*)"|'([^']*)'|([^\s>]+)))?/g;
            var am;
            while ( ( am = attrRe.exec( attrText ) ) !== null ) {
                var attrName = am[ 1 ];
                var attrValue = am[ 2 ] !== undefined ? am[ 2 ] :
                                ( am[ 3 ] !== undefined ? am[ 3 ] :
                                ( am[ 4 ] !== undefined ? am[ 4 ] : "" ) );
                el.setAttribute( attrName, decodeEntities( attrValue ) );
            }
            stack[ stack.length - 1 ].appendChild( el );
            if ( !selfClose && !VOID_TAGS[ tag ] ) {
                stack.push( el );
            }
        }
        return fragment;
    }

    function serializeNode( node ) {
        if ( node.nodeType === 3 ) {
            return escapeText( node.nodeValue );
        }
        var out = "<" + node.tagName.toLowerCase();
        node._attributes.keysArray().forEach( function( name ) {
            out += " " + name + "=\"" + escapeAttr( node.getAttribute( name ) ) + "\"";
        } );
        out += ">";
        node.childNodes.forEach( function( child ) {
            out += serializeNode( child );
        } );
        out += "</" + node.tagName.toLowerCase() + ">";
        return out;
    }

    // --- Selector engine ---------------------------------------------------
    //
    // Supports comma groups and descendant combinators, where each compound selector may combine
    // a tag name, an #id, .classes and [attr] or [attr=value] predicates.

    function parseCompound( text ) {
        var parts = { tag: null, id: null, classes: [], attrs: [] };
        var re = /([.#]?[a-zA-Z0-9_-]+|\[[^\]]+\])/g;
        var m;
        while ( ( m = re.exec( text ) ) !== null ) {
            var token = m[ 1 ];
            if ( token[ 0 ] === "#" ) {
                parts.id = token.slice( 1 );
            } else if ( token[ 0 ] === "." ) {
                parts.classes.push( token.slice( 1 ) );
            } else if ( token[ 0 ] === "[" ) {
                var inner = token.slice( 1, -1 );
                var eq = inner.indexOf( "=" );
                if ( eq >= 0 ) {
                    var attrName = inner.slice( 0, eq ).trim();
                    var attrVal = inner.slice( eq + 1 ).trim().replace( /^['"]|['"]$/g, "" );
                    parts.attrs.push( { name: attrName, value: attrVal } );
                } else {
                    parts.attrs.push( { name: inner.trim(), value: null } );
                }
            } else {
                parts.tag = token.toUpperCase();
            }
        }
        return parts;
    }

    function matchCompound( el, parts ) {
        if ( el.nodeType !== 1 ) {
            return false;
        }
        if ( parts.tag && el.tagName !== parts.tag ) {
            return false;
        }
        if ( parts.id && el.id !== parts.id ) {
            return false;
        }
        for ( var i = 0; i < parts.classes.length; i++ ) {
            if ( !el.classList.contains( parts.classes[ i ] ) ) {
                return false;
            }
        }
        for ( var j = 0; j < parts.attrs.length; j++ ) {
            var attr = parts.attrs[ j ];
            if ( !el.hasAttribute( attr.name ) ) {
                return false;
            }
            if ( attr.value !== null && el.getAttribute( attr.name ) !== attr.value ) {
                return false;
            }
        }
        return true;
    }

    function collectElements( root ) {
        var result = [];
        ( function walk( node ) {
            node.childNodes.forEach( function( child ) {
                if ( child.nodeType === 1 ) {
                    result.push( child );
                    walk( child );
                }
            } );
        } )( root );
        return result;
    }

    function querySelectorAll( scope, selector ) {
        var groups = selector.split( "," ).map( function( s ) { return s.trim(); } );
        var all = collectElements( scope );
        var matches = [];

        groups.forEach( function( group ) {
            var compounds = group.split( /\s+/ ).filter( Boolean ).map( parseCompound );
            all.forEach( function( el ) {
                var idx = compounds.length - 1;
                if ( !matchCompound( el, compounds[ idx ] ) ) {
                    return;
                }
                var cursor = el.parentNode;
                idx--;
                while ( idx >= 0 ) {
                    while ( cursor && !matchCompound( cursor, compounds[ idx ] ) ) {
                        cursor = cursor.parentNode;
                    }
                    if ( !cursor ) {
                        return;
                    }
                    cursor = cursor.parentNode;
                    idx--;
                }
                if ( matches.indexOf( el ) < 0 ) {
                    matches.push( el );
                }
            } );
        } );
        return matches;
    }

    // --- Nodes -------------------------------------------------------------

    function Node( document, nodeType, nodeName ) {
        EventTarget.call( this );
        this.ownerDocument = document;
        this.nodeType = nodeType;
        this.nodeName = nodeName;
        this.parentNode = null;
        this.childNodes = [];
    }
    Node.prototype = Object.create( EventTarget.prototype );

    Node.prototype.appendChild = function( child ) {
        if ( child.parentNode ) {
            child.parentNode.removeChild( child );
        }
        child.parentNode = this;
        this.childNodes.push( child );
        return child;
    };

    Node.prototype.insertBefore = function( child, ref ) {
        if ( child.parentNode ) {
            child.parentNode.removeChild( child );
        }
        child.parentNode = this;
        var idx = ref ? this.childNodes.indexOf( ref ) : -1;
        if ( idx < 0 ) {
            this.childNodes.push( child );
        } else {
            this.childNodes.splice( idx, 0, child );
        }
        return child;
    };

    Node.prototype.removeChild = function( child ) {
        var idx = this.childNodes.indexOf( child );
        if ( idx >= 0 ) {
            this.childNodes.splice( idx, 1 );
            child.parentNode = null;
        }
        return child;
    };

    Node.prototype.contains = function( node ) {
        var cursor = node;
        while ( cursor ) {
            if ( cursor === this ) {
                return true;
            }
            cursor = cursor.parentNode;
        }
        return false;
    };

    Node.prototype.querySelectorAll = function( selector ) {
        return querySelectorAll( this, selector );
    };

    Node.prototype.querySelector = function( selector ) {
        var result = querySelectorAll( this, selector );
        return result.length ? result[ 0 ] : null;
    };

    function TextNode( document, value ) {
        Node.call( this, document, 3, "#text" );
        this.nodeValue = value;
    }
    TextNode.prototype = Object.create( Node.prototype );

    function Element( document, tagName ) {
        Node.call( this, document, 1, tagName.toUpperCase() );
        this.tagName = tagName.toUpperCase();
        this._attributes = new AttributeMap();
        this.classList = new ClassList( this );
        this.dataset = makeDataset( this );
        this.style = new Proxy( {}, {
            get: function( target, prop ) {
                if ( prop in target ) {
                    return target[ prop ];
                }
                return "";
            },
            set: function( target, prop, value ) {
                target[ prop ] = value;
                return true;
            }
        } );
        this.offsetWidth = 0;
        this.offsetHeight = 0;
        this.value = "";
        this.disabled = false;
    }
    Element.prototype = Object.create( Node.prototype );

    Object.defineProperty( Element.prototype, "title", {
        get: function() { return this.getAttribute( "title" ) || ""; },
        set: function( value ) { this.setAttribute( "title", value ); },
        configurable: true
    } );

    Object.defineProperty( Element.prototype, "type", {
        get: function() { return this.getAttribute( "type" ) || ""; },
        set: function( value ) { this.setAttribute( "type", value ); },
        configurable: true
    } );

    Element.prototype.getAttribute = function( name ) {
        return this._attributes.get( name );
    };
    Object.defineProperty( Element.prototype, "className", {
        get: function() { return this.getAttribute( "class" ) || ""; },
        set: function( value ) { this.setAttribute( "class", value ); },
        configurable: true
    } );
    Element.prototype.setAttribute = function( name, value ) {
        if ( name === "class" ) {
            this._attributes.set( name, value );
            this.classList._classes = String( value ).split( /\s+/ ).filter( Boolean );
            return;
        }
        if ( name === "id" ) {
            this.id = String( value );
        }
        this._attributes.set( name, value );
    };
    Element.prototype.hasAttribute = function( name ) {
        return this._attributes.has( name );
    };
    Element.prototype.removeAttribute = function( name ) {
        if ( name === "class" ) {
            this.classList._classes = [];
        }
        this._attributes.remove( name );
    };

    Element.prototype.getElementsByClassName = function( name ) {
        return querySelectorAll( this, "." + name );
    };

    Object.defineProperty( Node.prototype, "parentElement", {
        get: function() {
            return this.parentNode && this.parentNode.nodeType === 1 ? this.parentNode : null;
        },
        configurable: true
    } );

    Object.defineProperty( Element.prototype, "firstChild", {
        get: function() { return this.childNodes[ 0 ] || null; },
        configurable: true
    } );
    Object.defineProperty( Element.prototype, "firstElementChild", {
        get: function() {
            for ( var i = 0; i < this.childNodes.length; i++ ) {
                if ( this.childNodes[ i ].nodeType === 1 ) {
                    return this.childNodes[ i ];
                }
            }
            return null;
        },
        configurable: true
    } );
    Object.defineProperty( Element.prototype, "nextElementSibling", {
        get: function() {
            if ( !this.parentNode ) {
                return null;
            }
            var siblings = this.parentNode.childNodes;
            var idx = siblings.indexOf( this );
            for ( var i = idx + 1; i < siblings.length; i++ ) {
                if ( siblings[ i ].nodeType === 1 ) {
                    return siblings[ i ];
                }
            }
            return null;
        },
        configurable: true
    } );
    Object.defineProperty( Element.prototype, "children", {
        get: function() {
            return this.childNodes.filter( function( n ) { return n.nodeType === 1; } );
        },
        configurable: true
    } );
    Object.defineProperty( Element.prototype, "textContent", {
        get: function() {
            return this.childNodes.map( function( n ) {
                return n.nodeType === 3 ? n.nodeValue : n.textContent;
            } ).join( "" );
        },
        set: function( value ) {
            this.childNodes = [];
            this.appendChild( new TextNode( this.ownerDocument, String( value ) ) );
        },
        configurable: true
    } );
    Object.defineProperty( Element.prototype, "innerText", {
        get: function() { return this.textContent; },
        set: function( value ) { this.textContent = value; },
        configurable: true
    } );
    Object.defineProperty( Element.prototype, "innerHTML", {
        get: function() {
            return this.childNodes.map( serializeNode ).join( "" );
        },
        set: function( html ) {
            this.childNodes = [];
            var fragment = parseHTML( this.ownerDocument, html );
            while ( fragment.childNodes.length ) {
                this.appendChild( fragment.childNodes[ 0 ] );
            }
        },
        configurable: true
    } );

    Element.prototype.cloneNode = function() {
        var copy = this.ownerDocument.createElement( this.tagName.toLowerCase() );
        var self = this;
        this._attributes.keysArray().forEach( function( name ) {
            copy.setAttribute( name, self.getAttribute( name ) );
        } );
        return copy;
    };

    Element.prototype.compareDocumentPosition = function( other ) {
        if ( other === this ) {
            return 0;
        }
        if ( this.contains( other ) ) {
            return 0x8 | 0x10; // CONTAINED_BY + FOLLOWING
        }
        if ( other.contains( this ) ) {
            return 0x10 | 0x4; // CONTAINS + PRECEDING
        }
        var all = collectElements( this.ownerDocument.documentElement );
        return all.indexOf( this ) < all.indexOf( other ) ? 0x4 : 0x2;
    };

    Element.prototype.click = function() {
        var event = this.ownerDocument.createEvent( "CustomEvent" );
        event.initCustomEvent( "click", true, true, {} );
        this.dispatchEvent( event );
    };

    Element.prototype.focus = function() {};
    Element.prototype.blur = function() {};
    Element.prototype.requestFullscreen = function() {};
    Element.prototype.insertAdjacentHTML = function( _position, html ) {
        var fragment = parseHTML( this.ownerDocument, html );
        while ( fragment.childNodes.length ) {
            this.appendChild( fragment.childNodes[ 0 ] );
        }
    };

    function DocumentFragment( document ) {
        Node.call( this, document, 11, "#document-fragment" );
    }
    DocumentFragment.prototype = Object.create( Node.prototype );

    // --- Document ----------------------------------------------------------

    function MockDocument() {
        EventTarget.call( this );
        this.nodeType = 9;
        this.nodeName = "#document";
        this.parentNode = null;

        this.documentElement = new Element( this, "html" );
        this.head = new Element( this, "head" );
        this.body = new Element( this, "body" );
        this.documentElement.appendChild( this.head );
        this.documentElement.appendChild( this.body );

        // In a real DOM the document node is the parent of <html>, so events dispatched on
        // elements bubble up to document-level listeners.
        this.documentElement.parentNode = this;

        this.activeElement = this.body;
        this.fullscreenElement = null;
    }
    MockDocument.prototype = Object.create( EventTarget.prototype );

    MockDocument.prototype.createElement = function( tagName ) {
        return new Element( this, tagName );
    };
    MockDocument.prototype.createTextNode = function( value ) {
        return new TextNode( this, value );
    };
    MockDocument.prototype.createDocumentFragment = function() {
        return new DocumentFragment( this );
    };
    MockDocument.prototype.createEvent = function() {
        return new MockCustomEvent();
    };

    MockDocument.prototype.getElementById = function( id ) {
        var found = null;
        collectElements( this.documentElement ).forEach( function( el ) {
            if ( el.id === id ) {
                found = el;
            }
        } );
        return found;
    };

    MockDocument.prototype.querySelector = function( selector ) {
        var result = querySelectorAll( this.documentElement, selector );
        return result.length ? result[ 0 ] : null;
    };
    MockDocument.prototype.querySelectorAll = function( selector ) {
        return querySelectorAll( this.documentElement, selector );
    };
    MockDocument.prototype.getElementsByClassName = function( name ) {
        return querySelectorAll( this.documentElement, "." + name );
    };
    MockDocument.prototype.exitFullscreen = function() {};

    // --- Window with manual timers -----------------------------------------

    function createWindow( document, NodeGlobal ) {
        var timerQueue = [];
        var nextTimerId = 1;

        var window = new EventTarget();
        window.window = window;
        window.self = window;
        window.document = document;
        window.location = { hash: "", search: "", href: "http://localhost/" };
        window.innerWidth = 1280;
        window.innerHeight = 800;
        window.navigator = { userAgent: "impress.js-node-mock" };
        window.Node = NodeGlobal;
        window.frameElement = null;
        window.console = console;
        window.onunload = null;
        window.scrollTo = function() {};
        window.setInterval = function() { return 0; };
        window.clearInterval = function() {};
        window.open = function() {
            return {
                closed: false,
                close: function() {},
                document: new MockDocument()
            };
        };

        window.setTimeout = function( fn ) {
            var id = nextTimerId++;
            timerQueue.push( { id: id, fn: fn } );
            return id;
        };
        window.clearTimeout = function( id ) {
            timerQueue = timerQueue.filter( function( entry ) { return entry.id !== id; } );
        };

        // Run every timer currently queued, including ones scheduled while flushing.
        window.flushTimers = function() {
            var guard = 0;
            while ( timerQueue.length && guard < 10000 ) {
                var entry = timerQueue.shift();
                entry.fn();
                guard++;
            }
        };

        window.pendingTimers = function() {
            return timerQueue.length;
        };

        return window;
    }

    module.exports = {
        Node: {
            DOCUMENT_POSITION_PRECEDING: 0x2,
            DOCUMENT_POSITION_FOLLOWING: 0x4,
            DOCUMENT_POSITION_CONTAINS: 0x8,
            DOCUMENT_POSITION_CONTAINED_BY: 0x10
        },
        CustomEvent: MockCustomEvent,

        // Listener exceptions seen during event dispatch (mirrors the browser console).
        eventErrors: eventErrors,
        clearEventErrors: function() {
            eventErrors.length = 0;
        },

        createEnv: function() {
            var document = new MockDocument();
            var window = createWindow( document, module.exports.Node );
            document.defaultView = window;
            return { document: document, window: window };
        }
    };

} )();
