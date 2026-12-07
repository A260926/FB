/*
* iziToast | v1.5.0
* http://izitoast.marcelodolza.com
* by Marcelo Dolza.
*/

(function (root, factory) {
	if(typeof define === 'function' && define.amd) {
		define([], factory(root));
	} else if(typeof exports === 'object') {
		module.exports = factory(root);
	} else {
		root.iziToast = factory(root);
	}
})(typeof global !== 'undefined' ? global : window || this.window || this.global, function (root) {

	'use strict';

	//
	// Variables
	//
	var $iziToast = {},
		PLUGIN_NAME = 'iziToast',
		ISMOBILE = (/Mobi/.test(navigator.userAgent)) ? true : false,
		ISCHROME = /Chrome/.test(navigator.userAgent) && /Google Inc/.test(navigator.vendor),
		ISFIREFOX = typeof InstallTrigger !== 'undefined',
		ACCEPTSTOUCH = 'ontouchstart' in document.documentElement,
		POSITIONS = ['bottomRight','bottomLeft','bottomCenter','topRight','topLeft','topCenter','center'],
		THEMES = {
			info: {
				color: 'blue',
				icon: 'ico-info'
			},
			success: {
				color: 'green',
				icon: 'ico-success'
			},
			warning: {
				color: 'orange',
				icon: 'ico-warning'
			},
			error: {
				color: 'red',
				icon: 'ico-error'
			},
			question: {
				color: 'yellow',
				icon: 'ico-question'
			}
		},
		MOBILEWIDTH = 568,
		CONFIG = {},
		// Tracks toasts already running their close lifecycle so repeated
		// hide() calls during the exit animation cannot double-fire callbacks.
		closingToasts = new WeakMap();

	$iziToast.children = {};

	// Default settings
	var defaults = {
		id: null, 
		class: '',
		title: '',
		titleColor: '',
		titleSize: '',
		titleLineHeight: '',
		message: '',
		messageColor: '',
		messageSize: '',
		messageLineHeight: '',
		backgroundColor: '',
		theme: 'light', // dark
		color: '', // blue, red, green, yellow
		icon: '',
		iconText: '',
		iconColor: '',
		iconUrl: null,
		image: '',
		imageWidth: 50,
		maxWidth: null,
		zindex: null,
		layout: 1,
		balloon: false,
		close: true,
		closeOnEscape: false,
		closeOnClick: false,
		displayMode: 0,
		position: 'bottomRight', // bottomRight, bottomLeft, topRight, topLeft, topCenter, bottomCenter, center
		target: '',
		targetFirst: true,
		timeout: 5000,
		rtl: false,
		animateInside: true,
		drag: true,
		pauseOnHover: true,
		resetOnHover: false,
		progressBar: true,
		progressBarColor: '',
		progressBarEasing: 'linear',
		overlay: false,
		overlayClose: false,
		overlayColor: 'rgba(0, 0, 0, 0.6)',
		transitionIn: 'fadeInUp', // bounceInLeft, bounceInRight, bounceInUp, bounceInDown, fadeIn, fadeInDown, fadeInUp, fadeInLeft, fadeInRight, flipInX
		transitionOut: 'fadeOut', // fadeOut, fadeOutUp, fadeOutDown, fadeOutLeft, fadeOutRight, flipOutX
		transitionInMobile: 'fadeInUp',
		transitionOutMobile: 'fadeOutDown',
		buttons: {},
		inputs: {},
		onOpening: function () {},
		onOpened: function () {},
		onClosing: function () {},
		onClosed: function () {},
		onClick: function () {}
	};


	//
	// Methods
	//


	/**
	 * Polyfill for remove() method
	 */
	if(!('remove' in Element.prototype)) {
		Element.prototype.remove = function() {
			if(this.parentNode) {
				this.parentNode.removeChild(this);
			}
		};
	}

	/*
     * Polyfill for CustomEvent for IE >= 9
     * https://developer.mozilla.org/en-US/docs/Web/API/CustomEvent/CustomEvent#Polyfill
     */
    if(typeof window.CustomEvent !== 'function') {
        var CustomEventPolyfill = function (event, params) {
            params = params || { bubbles: false, cancelable: false, detail: undefined };
            var evt = document.createEvent('CustomEvent');
            evt.initCustomEvent(event, params.bubbles, params.cancelable, params.detail);
            return evt;
        };

        CustomEventPolyfill.prototype = window.Event.prototype;

        window.CustomEvent = CustomEventPolyfill;
    }

	/**
	 * A simple forEach() implementation for Arrays, Objects and NodeLists
	 * @private
	 * @param {Array|Object|NodeList} collection Collection of items to iterate
	 * @param {Function} callback Callback function for each iteration
	 * @param {Array|Object|NodeList} scope Object/NodeList/Array that forEach is iterating over (aka `this`)
	 */
	var forEach = function (collection, callback, scope) {
		if(Object.prototype.toString.call(collection) === '[object Object]') {
			for (var prop in collection) {
				if(Object.prototype.hasOwnProperty.call(collection, prop)) {
					callback.call(scope, collection[prop], prop, collection);
				}
			}
		} else {
			if(collection){
				for (var i = 0, len = collection.length; i < len; i++) {
					callback.call(scope, collection[i], i, collection);
				}
			}
		}
	};

	/**
	 * Merge defaults with user options
	 * @private
	 * @param {Object} defaults Default settings
	 * @param {Object} options User options
	 * @returns {Object} Merged values of defaults and options
	 */
	var extend = function (defaults, options) {
		var extended = {};
		forEach(defaults, function (value, prop) {
			extended[prop] = defaults[prop];
		});
		forEach(options, function (value, prop) {
			extended[prop] = options[prop];
		});
		return extended;
	};

	/**
	 * Modal layer stack
	 * ------------------
	 * Every toast opened with `overlay: true` registers as a modal layer.
	 * Ordinary (non-overlay) notifications never register and keep showing
	 * in parallel.
	 *
	 * The stack owns a single shared mask element plus one document key
	 * listener (Escape + Tab trap) and one mask click delegate. Mask, Escape,
	 * backdrop click and focus restoration are always resolved against the
	 * topmost layer that has not been released yet. Layers stay in the stack
	 * while their exit animation runs and are removed only after the closing
	 * timer finishes, so repeated hide() calls during the animation are
	 * idempotent and every resource is released exactly once.
	 * @private
	 */
	var ModalStack = (function () {

		var FOCUSABLE_SELECTOR = [
			'a[href]',
			'area[href]',
			'button:not([disabled])',
			'input:not([disabled]):not([type="hidden"])',
			'select:not([disabled])',
			'textarea:not([disabled])',
			'[tabindex]:not([tabindex="-1"])',
			'[contenteditable]:not([contenteditable="false"])'
		].join(',');

		var layers = [];        // bottom (index 0) -> top (last)
		var focusTrail = [];    // activeElement captured before each modal opened
		var overlay = null;
		var overlayTimer = null;
		var keyHandlerInstalled = false;

		function isElement(node) {
			return !!(node && node.nodeType === 1);
		}

		/**
		 * A saved focus node can be restored only when it is still connected,
		 * enabled and not explicitly hidden.
		 */
		function isRestorable(node) {
			if (!isElement(node) || !node.isConnected) return false;
			if (node.disabled === true) return false;
			if (node.hasAttribute && node.hasAttribute('disabled')) return false;
			if (node.hidden === true || (node.hasAttribute && node.hasAttribute('hidden'))) return false;
			if (node.style && node.style.display === 'none') return false;
			if (node.getAttribute && node.getAttribute('aria-hidden') === 'true') return false;
			return typeof node.focus === 'function';
		}

		function focusNode(node) {
			if (!node || typeof node.focus !== 'function') return null;
			try {
				node.focus();
			} catch (err) { /* focus is best-effort */ }
			return document.activeElement || null;
		}

		/**
		 * Live list of tabbable controls inside a layer. Queried on every Tab
		 * press so disabled controls and buttons/inputs added after opening
		 * are taken into account.
		 */
		function getFocusable(layer) {
			var root = layer && layer.toast;
			var result = [];
			if (!root || !root.querySelectorAll) return result;
			var nodes = root.querySelectorAll(FOCUSABLE_SELECTOR);
			for (var i = 0; i < nodes.length; i++) {
				var el = nodes[i];
				if (el.disabled === true) continue;
				if (el.type === 'hidden') continue;
				if (el.hasAttribute && el.hasAttribute('disabled')) continue;
				if (el.hidden || (el.hasAttribute && el.hasAttribute('hidden'))) continue;
				if (el.style && el.style.display === 'none') continue;
				result.push(el);
			}
			return result;
		}

		function findIndex(ref) {
			var key = String(ref);
			for (var i = 0; i < layers.length; i++) {
				if (String(layers[i].ref) === key) return i;
			}
			return -1;
		}

		function topLayer() {
			return layers.length ? layers[layers.length - 1] : null;
		}

		function clearOverlayTimer() {
			if (overlayTimer !== null) {
				clearTimeout(overlayTimer);
				overlayTimer = null;
			}
		}

		function createOverlay() {
			var el = document.createElement('div');
			el.className = PLUGIN_NAME + '-overlay ' + PLUGIN_NAME + '-overlay-stack fadeIn';
			el.setAttribute('data-iziToast-stack', '1');
			el.addEventListener('click', onOverlayClick);
			document.body.appendChild(el);
			return el;
		}

		/**
		 * Reconcile the shared mask with the current top layer: ref list for
		 * compatibility, top layer overlay color and z-index band.
		 */
		function syncOverlay() {
			if (!overlay || !overlay.isConnected) {
				overlay = createOverlay();
			}
			var current = topLayer();
			overlay.setAttribute('data-iziToast-ref', layers.map(function (layer) {
				return layer.ref;
			}).join(','));
			overlay.classList.remove('fadeOut');
			if (!overlay.classList.contains('fadeIn')) {
				overlay.classList.add('fadeIn');
			}
			if (current && current.settings) {
				if (current.settings.overlayColor) {
					overlay.style.background = current.settings.overlayColor;
				}
				var z = current.settings.zindex;
				if (z !== null && z !== undefined && z !== '' && !isNaN(z)) {
					overlay.style.zIndex = String(Number(z) - 1);
				} else {
					overlay.style.zIndex = '';
				}
			}
		}

		function scheduleOverlayRemoval() {
			clearOverlayTimer();
			if (overlay) {
				overlay.classList.remove('fadeIn');
				overlay.classList.add('fadeOut');
			}
			overlayTimer = setTimeout(function () {
				overlayTimer = null;
				if (overlay && overlay.parentNode) {
					overlay.parentNode.removeChild(overlay);
				}
				overlay = null;
			}, 700);
		}

		function removeOverlayNow() {
			clearOverlayTimer();
			if (overlay && overlay.parentNode) {
				overlay.parentNode.removeChild(overlay);
			}
			overlay = null;
		}

		/** Move focus into a layer unless it already owns focus. */
		function focusIntoLayer(layer) {
			if (!layer) return null;
			var active = document.activeElement;
			if (isElement(active) && layer.toast.contains(active) && active.disabled !== true) {
				return active;
			}
			var items = getFocusable(layer);
			if (items.length) {
				return focusNode(items[0]);
			}
			// A modal with no tabbable controls anchors focus on the toast
			// container itself (tabindex="-1": programmatically focusable,
			// but never part of the Tab cycle).
			if (layer.toast && layer.toast.setAttribute && !layer.toast.hasAttribute('tabindex')) {
				layer.toast.setAttribute('tabindex', '-1');
			}
			return focusNode(layer.toast);
		}

		/**
		 * Focus fallback chain when the whole modal stack drains:
		 * the saved anchors in open order (skipping nodes that were removed
		 * or disabled meanwhile), then the first focusable element left in
		 * the document, then the body.
		 */
		function restoreFocus() {
			for (var i = focusTrail.length - 1; i >= 0; i--) {
				var candidate = focusTrail[i];
				if (isRestorable(candidate)) {
					return focusNode(candidate);
				}
			}
			var all = document.querySelectorAll(FOCUSABLE_SELECTOR);
			for (var j = 0; j < all.length; j++) {
				if (isRestorable(all[j])) {
					return focusNode(all[j]);
				}
			}
			return focusNode(document.body);
		}

		/** Keep Tab / Shift+Tab cycling inside the top layer's live controls. */
		function trapTab(event, layer) {
			var items = getFocusable(layer);
			if (!items.length) {
				event.preventDefault();
				return;
			}
			var active = document.activeElement;
			var currentIndex = -1;
			for (var i = 0; i < items.length; i++) {
				if (items[i] === active) {
					currentIndex = i;
					break;
				}
			}
			var next;
			if (event.shiftKey) {
				next = (currentIndex <= 0) ? items[items.length - 1] : items[currentIndex - 1];
			} else {
				next = (currentIndex === -1 || currentIndex === items.length - 1) ? items[0] : items[currentIndex + 1];
			}
			event.preventDefault();
			focusNode(next);
		}

		function isEscapeEvent(event) {
			var key = event.key || '';
			var code = event.keyCode || event.which || 0;
			return key === 'Escape' || key === 'Esc' || code === 27;
		}

		function onKeyDown(event) {
			var layer = topLayer();
			if (!layer) return;

			if (event.key === 'Tab' || event.keyCode === 9 || event.which === 9) {
				trapTab(event, layer);
				return;
			}

			if (isEscapeEvent(event) && layer.settings && layer.settings.closeOnEscape) {
				event.preventDefault();
				closeLayer(layer, 'esc');
			}
		}

		function onKeyUp(event) {
			// Backwards-compatible Escape path (the original plugin listened on keyup).
			var layer = topLayer();
			if (!layer) return;
			if (isEscapeEvent(event) && layer.settings && layer.settings.closeOnEscape) {
				closeLayer(layer, 'esc');
			}
		}

		/**
		 * Safety net for focus escaped outside the top modal (for example an
		 * opt-in autofocus on a parallel non-modal toast): pull it back.
		 */
		function onFocusCapture(event) {
			var layer = topLayer();
			if (!layer) return;
			var target = event.target;
			if (isElement(target) && layer.toast && layer.toast.contains(target)) return;
			focusIntoLayer(layer);
		}

		function onOverlayClick(event) {
			var layer = topLayer();
			if (!layer) return;
			if (layer.settings && layer.settings.overlayClose) {
				event.preventDefault();
				closeLayer(layer, 'overlay');
			}
		}

		function closeLayer(layer, closedBy) {
			if (typeof $iziToast.hide === 'function') {
				$iziToast.hide(layer.settings, layer.toast, closedBy);
			}
		}

		function installKeyHandler() {
			if (keyHandlerInstalled) return;
			document.addEventListener('keydown', onKeyDown, false);
			document.addEventListener('keyup', onKeyUp, false);
			document.addEventListener('focus', onFocusCapture, true);
			keyHandlerInstalled = true;
		}

		function uninstallKeyHandler() {
			if (!keyHandlerInstalled) return;
			document.removeEventListener('keydown', onKeyDown, false);
			document.removeEventListener('keyup', onKeyUp, false);
			document.removeEventListener('focus', onFocusCapture, true);
			keyHandlerInstalled = false;
		}

		/** Register a newly created modal toast as the topmost layer. */
		function register(layer) {
			layer.state = 'active';
			layers.push(layer);
			focusTrail.push(isElement(layer.prevActive) ? layer.prevActive : null);
			clearOverlayTimer();
			syncOverlay();
			installKeyHandler();
			focusIntoLayer(layer);
			return layer;
		}

		/** Mark a layer closing; it remains in the stack until its animation ends. */
		function beginClose(ref) {
			var index = findIndex(ref);
			if (index === -1) return;
			layers[index].state = 'closing';
			var hasActiveLayer = false;
			for (var i = 0; i < layers.length; i++) {
				if (layers[i].state !== 'closing') {
					hasActiveLayer = true;
					break;
				}
			}
			// The shared mask fades only once every layer is exiting. Closing
			// a lower layer while a top layer is alive leaves the mask intact.
			if (!hasActiveLayer) {
				scheduleOverlayRemoval();
			}
		}

		/** Release a layer after its exit animation and hand focus over. */
		function release(ref) {
			var index = findIndex(ref);
			// Unknown ref means the layer was already released or the stack
			// was reset by destroy(); a late close timer must not touch focus.
			if (index === -1) return null;
			var removed = layers.splice(index, 1)[0];

			if (layers.length === 0) {
				restoreFocus();
				focusTrail = [];
				if (overlay && overlay.parentNode && overlayTimer === null) {
					removeOverlayNow();
				}
			} else {
				syncOverlay();
				// A lower layer went away while a top layer survives: focus
				// stays inside the surviving top layer.
				focusIntoLayer(topLayer());
			}
			return removed;
		}

		function has(ref) {
			return findIndex(ref) !== -1;
		}

		function reset() {
			layers = [];
			focusTrail = [];
			clearOverlayTimer();
			removeOverlayNow();
			uninstallKeyHandler();
		}

		return {
			register: register,
			beginClose: beginClose,
			release: release,
			reset: reset,
			has: has,
			top: topLayer,
			depth: function () { return layers.length; },
			layers: function () { return layers.slice(); },
			getFocusable: function (layer) { return getFocusable(layer || topLayer()); }
		};
	})();

	$iziToast.modalStack = ModalStack;

	/**
	 * Create inputs
	 * @private
	 */
	var createInput = function(inputObj) {
		var allowedAttributes = ['type', 'id', 'class', 'name', 'style', 'placeholder', 'min', 'max', 'minlength', 'maxlength', 'min', 'disabled', 'readonly', 'required', 'size', 'multiple', 'value'],
				allowedInputs = ['select', 'checkbox', 'color', 'date', 'datetime-local', 'email', 'file', 'hidden', 'image', 'month', 'number', 'password', 'radio', 'range', 'search', 'tel', 'text', 'time', 'url', 'week'],
				wrap = document.createElement('div'),
				input;

		if(inputObj.type && allowedInputs.indexOf(inputObj.type) !== -1){

			var type =  inputObj.type === 'select' ? 'select' : 'input'
			input = document.createElement(type);
			Object.keys(inputObj).forEach( function(key) {
				if(allowedAttributes.indexOf(key) !== -1){
					input.setAttribute(key, inputObj[key])
				}
			});

			if(inputObj.options && inputObj.options.length > 0 && inputObj.type === 'select'){

				inputObj.options.forEach( function(item) {
					var option = document.createElement('option');
					option.textContent = item.text;
					option.value = item.value
					
					input.appendChild(option);
				});
			}
		}
		wrap.appendChild(input);

		if(inputObj.label){
			var label = document.createElement('label');
			if(inputObj.for){
				label.setAttribute('for', inputObj.for);
				label.textContent = inputObj.label;
			}
			input.parentNode.insertBefore(label, input.nextSibling);
		}
		return wrap
	};

	/**
	 * Generates new ID
	 * @private
	 */
	var generateId = function(params) {
		var newId = btoa(encodeURIComponent(params));
		return newId.replace(/=/g, "");
	};

	/**
	 * Checks if is a color
	 * @private
	 */
	var isColor = function(color){
		if( color.substring(0,1) == '#' || color.substring(0,3) == 'rgb' || color.substring(0,3) == 'hsl' ){
			return true;
		} else {
			return false;
		}
	};

	/**
	 * Checks if is a Base64 string
	 * @private
	 */
	var isBase64 = function(str) {
		try {
			return btoa(atob(str)) == str;
		} catch (err) {
			return false;
		}
	};

		/**
	 * Displays a log message
	 * @private
	 */
	var Log = function(str) {
		return console.warn('['+PLUGIN_NAME+']', str);
	};

	/**
	 * Drag method of toasts
	 * @private
	 */
	var drag = function() {

		return {
			move: function(toast, instance, settings, xpos) {

				var opacity,
					opacityRange = 0.3,
					distance = 180;
					
				if(xpos !== 0){
					
					toast.classList.add(PLUGIN_NAME+'-dragged');

					toast.style.transform = 'translateX('+xpos + 'px)';

					if(xpos > 0){
						opacity = (distance-xpos) / distance;
						if(opacity < opacityRange){
							instance.hide(extend(settings, { transitionOut: 'fadeOutRight', transitionOutMobile: 'fadeOutRight' }), toast, 'drag');
						}
					} else {
						opacity = (distance+xpos) / distance;
						if(opacity < opacityRange){
							instance.hide(extend(settings, { transitionOut: 'fadeOutLeft', transitionOutMobile: 'fadeOutLeft' }), toast, 'drag');
						}
					}
					toast.style.opacity = opacity;

					if(opacity < opacityRange){

						if(ISCHROME || ISFIREFOX) toast.style.left = xpos+'px';

						toast.parentNode.style.opacity = opacityRange;

						this.stopMoving(toast, null);
					}
				}
			},
			startMoving: function(toast, instance, settings, e) {

				e = e || window.event;
				var posX = ((ACCEPTSTOUCH) ? e.touches[0].clientX : e.clientX),
						toastLeft = toast.style.transform.replace('px)', '');
						toastLeft = toastLeft.replace('translateX(', '');
				var offsetX = posX - toastLeft;

				if(settings.transitionIn){
					toast.classList.remove(settings.transitionIn);
				}
				if(settings.transitionInMobile){
					toast.classList.remove(settings.transitionInMobile);
				}
				toast.style.transition = '';

				if(ACCEPTSTOUCH) {
					document.ontouchmove = function(e) {
						e.preventDefault();
						e = e || window.event;
						var posX = e.touches[0].clientX,
								finalX = posX - offsetX;
						drag.move(toast, instance, settings, finalX);
					};
				} else {
					document.onmousemove = function(e) {
						e.preventDefault();
						e = e || window.event;
						var posX = e.clientX,
								finalX = posX - offsetX;
							drag.move(toast, instance, settings, finalX);
					};
				}

			},
			stopMoving: function(toast, e) {

				if(ACCEPTSTOUCH) {
						document.ontouchmove = function() {};
				} else {
					document.onmousemove = function() {};
				}

				toast.style.opacity = '';
				toast.style.transform = '';

				if(toast.classList.contains(PLUGIN_NAME+'-dragged')){
					
					toast.classList.remove(PLUGIN_NAME+'-dragged');

					toast.style.transition = 'transform 0.4s ease, opacity 0.4s ease';
					setTimeout(function() {
						toast.style.transition = '';
					}, 400);
				}

			}
		};

	}();


	/**
	 * Set settings
	 * @public
	 */
	$iziToast.setSetting = function (ref, option, value) {

		$iziToast.children[ref][option] = value;

	};


	/**
	 * Get settings
	 * @public
	 */
	$iziToast.getSettings = function (ref, option) {

		if(option){
			try {
				return $iziToast.children[ref][option];
			} catch (error) {
				console.warn(error)
				Log('invalid option.')
			}
		} else {
			return $iziToast.children[ref];
		}


	};


	/**
	 * Destroy the current initialization.
	 * @public
	 */
	$iziToast.destroy = function () {

		// Release the modal stack (mask, key/focus listeners, focus trail).
		if (ModalStack && typeof ModalStack.reset === 'function') {
			ModalStack.reset();
		}

		forEach(document.querySelectorAll('.'+PLUGIN_NAME+'-overlay'), function(element, index) {
			element.remove();
		});

		forEach(document.querySelectorAll('.'+PLUGIN_NAME+'-wrapper'), function(element, index) {
			element.remove();
		});

		forEach(document.querySelectorAll('.'+PLUGIN_NAME), function(element, index) {
			element.remove();
		});

		this.children = {};

		// Remove event listeners
		document.removeEventListener(PLUGIN_NAME+'-opened', {}, false);
		document.removeEventListener(PLUGIN_NAME+'-opening', {}, false);
		document.removeEventListener(PLUGIN_NAME+'-closing', {}, false);
		document.removeEventListener(PLUGIN_NAME+'-closed', {}, false);
		document.removeEventListener('keyup', {}, false);

		// Reset variables
		CONFIG = {};
	};


	/**
	 * Initialize Plugin
	 * @public
	 * @param {Object} options User settings
	 */
	$iziToast.settings = function (options) {

		// Destroy any existing initializations
		$iziToast.destroy();

		CONFIG = options;
		defaults = extend(defaults, options || {});
	};


	/**
	 * Building themes functions.
	 * @public
	 * @param {Object} options User settings
	 */
	forEach(THEMES, function (theme, name) {

		$iziToast[name] = function (options) {

			var settings = extend(CONFIG, options || {});
			settings = extend(theme, settings || {});

			this.show(settings);
		};

	});


	/**
	 * Do the calculation to move the progress bar
	 * @private
	 */
	$iziToast.progress = function (options, $toast, callback) {

		var that = this,
			ref = $toast.getAttribute('data-iziToast-ref'),
			settings = extend(this.children[ref], options || {}),
			$elem = $toast.querySelector('.'+PLUGIN_NAME+'-progressbar div');

		return {
			start: function() {

				if(typeof settings.time.REMAINING == 'undefined'){

					$toast.classList.remove(PLUGIN_NAME+'-reseted');

					if($elem !== null){
						$elem.style.transition = 'width '+ settings.timeout +'ms '+settings.progressBarEasing;
						$elem.style.width = '0%';
					}
					settings.time.START = new Date().getTime();
					settings.time.END = settings.time.START + settings.timeout;
					settings.time.TIMER = setTimeout(function() {

						clearTimeout(settings.time.TIMER);

						if(!$toast.classList.contains(PLUGIN_NAME+'-closing')){
							that.hide(settings, $toast, 'timeout');

							if(typeof callback === 'function'){
								callback.apply(that);
							}
						}
					}, settings.timeout);

					that.setSetting(ref, 'time', settings.time);
				}
			},
			pause: function() {

				if(typeof settings.time.START !== 'undefined' && !$toast.classList.contains(PLUGIN_NAME+'-paused') && !$toast.classList.contains(PLUGIN_NAME+'-reseted')){

					$toast.classList.add(PLUGIN_NAME+'-paused');

				settings.time.REMAINING = settings.time.END - new Date().getTime();

				clearTimeout(settings.time.TIMER);

				that.setSetting(ref, 'time', settings.time);

				if($elem !== null){
					var computedStyle = window.getComputedStyle($elem),
						propertyWidth = computedStyle.getPropertyValue('width');

					$elem.style.transition = 'none';
					$elem.style.width = propertyWidth;					
				}

				if(typeof callback === 'function'){
					setTimeout(function() {
						callback.apply(that);						
					}, 10);
				}
			}
			},
			resume: function() {

				if(typeof settings.time.REMAINING !== 'undefined'){

					$toast.classList.remove(PLUGIN_NAME+'-paused');

						if($elem !== null){
							$elem.style.transition = 'width '+ settings.time.REMAINING +'ms '+settings.progressBarEasing;
							$elem.style.width = '0%';
						}

						settings.time.END = new Date().getTime() + settings.time.REMAINING;
						settings.time.TIMER = setTimeout(function() {

						clearTimeout(settings.time.TIMER);

						if(!$toast.classList.contains(PLUGIN_NAME+'-closing')){

							that.hide(settings, $toast, 'timeout');

							if(typeof callback === 'function'){
								callback.apply(that);
							}
						}

					}, settings.time.REMAINING);

					that.setSetting(ref, 'time', settings.time);

				} else {
					this.start();
				}
			},
			reset: function(){

				clearTimeout(settings.time.TIMER);

				delete settings.time.REMAINING;

				that.setSetting(ref, 'time', settings.time);

				$toast.classList.add(PLUGIN_NAME+'-reseted');

				$toast.classList.remove(PLUGIN_NAME+'-paused');

				if($elem !== null){
					$elem.style.transition = 'none';
					$elem.style.width = '100%';
				}

				if(typeof callback === 'function'){
					setTimeout(function() {
						callback.apply(that);						
					}, 10);
				}
			}
		};

	};


	/**
	 * Close the specific Toast
	 * @public
	 * @param {Object} options User settings
	 */
	$iziToast.hide = function (options, $toast, closedBy) {

		if(typeof $toast != 'object' || $toast === null){
			$toast = document.querySelector($toast);
		}

		if(!$toast || !$toast.getAttribute){
			return;
		}

		var that = (this && this.children) ? this : $iziToast,
			ref = $toast.getAttribute('data-iziToast-ref'),
			record = $iziToast.children[ref];

		// Already released (animation finished and resources freed).
		if(!record){
			return;
		}

		// Repeated hide() while the exit animation is running is a no-op:
		// the first close owns the whole lifecycle and onClosed fires once.
		var closeState = closingToasts.get($toast);
		if(closeState && closeState.closing){
			return;
		}
		closingToasts.set($toast, { closing: true });

		var settings = extend(record, options || {});
			settings.closedBy = closedBy || null;

		delete settings.time.REMAINING;

		$toast.classList.add(PLUGIN_NAME+'-closing');

		// Hand the close to the modal stack. The stack keeps this layer in
		// the stack until the animation finishes and only removes the shared
		// mask when no layer (including closing ones) remains.
		ModalStack.beginClose(settings.ref);

		if(settings.transitionIn){
			$toast.classList.remove(settings.transitionIn);
		}

		if(settings.transitionInMobile){
			$toast.classList.remove(settings.transitionInMobile);
		}

		if(ISMOBILE || window.innerWidth <= MOBILEWIDTH){
			if(settings.transitionOutMobile)
				$toast.classList.add(settings.transitionOutMobile);
		} else {
			if(settings.transitionOut)
				$toast.classList.add(settings.transitionOut);
		}
		var H = $toast.parentNode.offsetHeight;
				$toast.parentNode.style.height = H+'px';
				$toast.style.pointerEvents = 'none';

		if(!ISMOBILE || window.innerWidth > MOBILEWIDTH){
			$toast.parentNode.style.transitionDelay = '0.2s';
		}

		try {
			var event = new CustomEvent(PLUGIN_NAME+'-closing', {detail: settings, bubbles: true, cancelable: true});
			document.dispatchEvent(event);
		} catch(ex){
			console.warn(ex);
		}

		if(typeof settings.onClosing === 'function'){
			settings.onClosing.apply(null, [that, settings, $toast, closedBy]);
		}

		setTimeout(function() {

			$toast.parentNode.style.height = '0px';
			$toast.parentNode.style.overflow = '';

			setTimeout(function(){

				// Release bookkeeping first so callbacks opened from
				// onClosed observe a consistent stack/children state.
				delete $iziToast.children[settings.ref];
				closingToasts.delete($toast);

				if($toast.parentNode){
					$toast.parentNode.remove();
				}

				// Remove the layer from the stack and transfer/restore focus
				// (after the DOM node is gone, so a removed focused node is
				// never handed back as the restoration target).
				ModalStack.release(settings.ref);

				try {
					var event = new CustomEvent(PLUGIN_NAME+'-closed', {detail: settings, bubbles: true, cancelable: true});
					document.dispatchEvent(event);
				} catch(ex){
					console.warn(ex);
				}

				if(typeof settings.onClosed === 'function'){
					settings.onClosed.apply(null, [that, settings, $toast, closedBy]);
				}

			}, 1000);
		}, 200);
	};


	/**
	 * Create and show the Toast
	 * @public
	 * @param {Object} options User settings
	 */
	$iziToast.show = function (options) {

		var that = (this && this.children) ? this : $iziToast;

		// Remember the element that had focus before this toast opened so the
		// modal stack can restore it (or fall back when it was removed).
		var previousActiveElement = document.activeElement || null;

		// Merge user options with defaults
		var settings = extend(CONFIG, options || {});
			settings = extend(defaults, settings);
			settings.time = {};
			
		if(settings.id === null){
			settings.id = generateId(settings.title+settings.message+settings.color);
		}

		settings.ref = new Date().getTime() + Math.floor((Math.random() * 10000000) + 1);

		$iziToast.children[settings.ref] = settings;

		try {
			if(settings.displayMode === 1 || settings.displayMode == 'once'){
				if(document.querySelectorAll('.'+PLUGIN_NAME+'#'+settings.id).length > 0){
					return false;
				}
			}
			if(settings.displayMode === 2 || settings.displayMode == 'replace'){
				forEach(document.querySelectorAll('.'+PLUGIN_NAME+'#'+settings.id), function(element, index) {
					that.hide(settings, element, 'replaced');
				});
			}
		} catch (error) {
			Log('Could not find an element with this selector: '+'#'+settings.id+'. Try to set an valid id.')
		}

		var $DOM = {
			body: document.querySelector('body'),
			toast: document.createElement('div'),
			toastBody: document.createElement('div'),
			toastTexts: document.createElement('div'),
			toastCapsule: document.createElement('div'),
			cover: document.createElement('div'),
			buttons: document.createElement('div'),
			inputs: document.createElement('div'),
			icon: !settings.iconUrl ? document.createElement('i') : document.createElement('img'),
			wrapper: null
		};

		$DOM.toast.setAttribute('data-iziToast-ref', settings.ref);
		$DOM.toast.setAttribute('role', 'alert');
		$DOM.toast.setAttribute('aria-live', 'assertive');
		$DOM.toast.setAttribute('aria-atomic', 'true');
		$DOM.toast.appendChild($DOM.toastBody);
		$DOM.toastCapsule.appendChild($DOM.toast);

		// CSS Settings
		(function(){

			$DOM.toast.classList.add(PLUGIN_NAME);
			$DOM.toast.classList.add(PLUGIN_NAME+'-opening');
			$DOM.toastCapsule.classList.add(PLUGIN_NAME+'-capsule');
			$DOM.toastBody.classList.add(PLUGIN_NAME + '-body');
			$DOM.toastTexts.classList.add(PLUGIN_NAME + '-texts');

			if(ISMOBILE || window.innerWidth <= MOBILEWIDTH){
				if(settings.transitionInMobile)
					$DOM.toast.classList.add(settings.transitionInMobile);
			} else {
				if(settings.transitionIn)
					$DOM.toast.classList.add(settings.transitionIn);
			}

			if(settings.class){
				var classes = settings.class.split(' ');
				forEach(classes, function (value, index) {
					$DOM.toast.classList.add(value);
				});
			}

			if(settings.id){ $DOM.toast.id = settings.id; }

			if(settings.rtl){
				$DOM.toast.classList.add(PLUGIN_NAME + '-rtl');
				$DOM.toast.setAttribute('dir', 'rtl');
			}

			if(settings.layout > 1){ $DOM.toast.classList.add(PLUGIN_NAME+'-layout'+settings.layout); }

			if(settings.balloon){ $DOM.toast.classList.add(PLUGIN_NAME+'-balloon'); }

			if(settings.maxWidth){
				if( !isNaN(settings.maxWidth) ){
					$DOM.toast.style.maxWidth = settings.maxWidth+'px';
				} else {
					$DOM.toast.style.maxWidth = settings.maxWidth;
				}
			}

			if(settings.theme !== '' || settings.theme !== 'light') {

				$DOM.toast.classList.add(PLUGIN_NAME+'-theme-'+settings.theme);
			}

			if(settings.color) { //#, rgb, rgba, hsl
				
				if( isColor(settings.color) ){
					$DOM.toast.style.background = settings.color;
				} else {
					$DOM.toast.classList.add(PLUGIN_NAME+'-color-'+settings.color);
				}
			}

			if(settings.backgroundColor) {
				$DOM.toast.style.background = settings.backgroundColor;
				if(settings.balloon){
					$DOM.toast.style.borderColor = settings.backgroundColor;				
				}
			}
		})();

		// Cover image
		(function(){
			if(settings.image) {
				$DOM.cover.classList.add(PLUGIN_NAME + '-cover');
				$DOM.cover.style.width = settings.imageWidth + 'px';

				if(isBase64(settings.image.replace(/ /g,''))){
					$DOM.cover.style.backgroundImage = 'url(data:image/png;base64,' + settings.image.replace(/ /g,'') + ')';
				} else {
					$DOM.cover.style.backgroundImage = 'url(' + settings.image + ')';
				}

				if(settings.rtl){
					$DOM.toastBody.style.marginRight = (settings.imageWidth + 10) + 'px';
				} else {
					$DOM.toastBody.style.marginLeft = (settings.imageWidth + 10) + 'px';				
				}
				$DOM.toast.appendChild($DOM.cover);
			}
		})();

		// Button close
		(function(){
			if(settings.close){
				
				$DOM.buttonClose = document.createElement('button');
				$DOM.buttonClose.type = 'button';
				$DOM.buttonClose.classList.add(PLUGIN_NAME + '-close');
				$DOM.buttonClose.setAttribute('aria-label', 'Close');
				$DOM.buttonClose.addEventListener('click', function (e) {
					e.stopPropagation();
					var button = e.target;
					that.hide(settings, $DOM.toast, 'button');
				});
				$DOM.toast.appendChild($DOM.buttonClose);
			} else {
				if(settings.rtl){
					$DOM.toast.style.paddingLeft = '18px';
				} else {
					$DOM.toast.style.paddingRight = '18px';
				}
			}
		})();

		// Progress Bar & Timeout
		(function(){

			if(settings.progressBar){
				$DOM.progressBar = document.createElement('div');
				$DOM.progressBarDiv = document.createElement('div');
				$DOM.progressBar.classList.add(PLUGIN_NAME + '-progressbar');
				$DOM.progressBarDiv.style.background = settings.progressBarColor;
				$DOM.progressBar.appendChild($DOM.progressBarDiv);
				$DOM.toast.appendChild($DOM.progressBar);
			}

			if(settings.timeout) {

				if(settings.pauseOnHover && !settings.resetOnHover){
					
					$DOM.toast.addEventListener('mouseenter', function (e) {
						that.progress(settings, $DOM.toast).pause();
					});
					$DOM.toast.addEventListener('mouseleave', function (e) {
						that.progress(settings, $DOM.toast).resume();
					});
				}

				if(settings.resetOnHover){

					$DOM.toast.addEventListener('mouseenter', function (e) {
						that.progress(settings, $DOM.toast).reset();
					});
					$DOM.toast.addEventListener('mouseleave', function (e) {
						that.progress(settings, $DOM.toast).start();
					});
				}
			}
		})();

		// Icon
		(function(){

			if(settings.iconUrl) {

				$DOM.icon.setAttribute('class', PLUGIN_NAME + '-icon');
				$DOM.icon.setAttribute('src', settings.iconUrl);

			} else if(settings.icon) {
				$DOM.icon.setAttribute('class', PLUGIN_NAME + '-icon ' + settings.icon);
				
				if(settings.iconText){
					$DOM.icon.appendChild(document.createTextNode(settings.iconText));
				}
				
				if(settings.iconColor){
					$DOM.icon.style.color = settings.iconColor;
				}				
			}

			if(settings.icon || settings.iconUrl) {

				if(settings.rtl){
					$DOM.toastBody.style.paddingRight = '33px';
				} else {
					$DOM.toastBody.style.paddingLeft = '33px';				
				}

				$DOM.toastBody.appendChild($DOM.icon);
			}

		})();

		// Title & Message
		(function(){
			if(settings.title.length > 0) {

				$DOM.strong = document.createElement('strong');
				$DOM.strong.classList.add(PLUGIN_NAME + '-title');
				$DOM.strong.textContent = settings.title;
				$DOM.toastTexts.appendChild($DOM.strong);

				if(settings.titleColor) {
					$DOM.strong.style.color = settings.titleColor;
				}
				if(settings.titleSize) {
					if( !isNaN(settings.titleSize) ){
						$DOM.strong.style.fontSize = settings.titleSize+'px';
					} else {
						$DOM.strong.style.fontSize = settings.titleSize;
					}
				}
				if(settings.titleLineHeight) {
					if( !isNaN(settings.titleSize) ){
						$DOM.strong.style.lineHeight = settings.titleLineHeight+'px';
					} else {
						$DOM.strong.style.lineHeight = settings.titleLineHeight;
					}
				}
			}

			if(settings.message.length > 0) {

				$DOM.p = document.createElement('p');
				$DOM.p.classList.add(PLUGIN_NAME + '-message');
				$DOM.p.textContent = settings.message;
				$DOM.toastTexts.appendChild($DOM.p);

				if(settings.messageColor) {
					$DOM.p.style.color = settings.messageColor;
				}
				if(settings.messageSize) {
					if( !isNaN(settings.titleSize) ){
						$DOM.p.style.fontSize = settings.messageSize+'px';
					} else {
						$DOM.p.style.fontSize = settings.messageSize;
					}
				}
				if(settings.messageLineHeight) {
					
					if( !isNaN(settings.titleSize) ){
						$DOM.p.style.lineHeight = settings.messageLineHeight+'px';
					} else {
						$DOM.p.style.lineHeight = settings.messageLineHeight;
					}
				}
			}

			if(settings.title.length > 0 && settings.message.length > 0) {
				if(settings.rtl){
					$DOM.strong.style.marginLeft = '10px';
				} else if(settings.layout !== 2 && !settings.rtl) {
					$DOM.strong.style.marginRight = '10px';	
				}
			}
		})();

		$DOM.toastBody.appendChild($DOM.toastTexts);

		// Inputs
		var $inputs;
		(function(){
			if(settings.inputs.length > 0) {

				$DOM.inputs.classList.add(PLUGIN_NAME + '-inputs');

				forEach(settings.inputs, function (value, index) {

					$DOM.inputs.appendChild(createInput(value[0]));

					$inputs = $DOM.inputs.childNodes;

					$inputs[index].classList.add(PLUGIN_NAME + '-inputs-child');

					if(value[3]){ // Check if 'focus' param is true
						setTimeout(function() {
							$inputs[index].focus();
						}, 300);
					}

					$inputs[index].addEventListener(value[1], function (e) {
						var ts = value[2];

						var elements = {
							toast: $DOM.toast,
							currentInput: this,
							buttons: $DOM.buttons,
							inputs: $inputs
						}
						return ts(that, settings, elements, e);
					});
				});
				$DOM.toastBody.appendChild($DOM.inputs);
			}
		})();

		// Buttons
		(function(){
			if(settings.buttons.length > 0) {

				$DOM.buttons.classList.add(PLUGIN_NAME + '-buttons');

				forEach(settings.buttons, function (value, index) {

					var btn = document.createElement('button');
							btn.setAttribute('type', 'button');
							btn.textContent = value[0]
					$DOM.buttons.appendChild(btn);

					var $btns = $DOM.buttons.childNodes;

					$btns[index].classList.add(PLUGIN_NAME + '-buttons-child');

					if(value[2]){ // Check if 'focus' param is true
						setTimeout(function() {
							$btns[index].focus();
						}, 300);
					}

					$btns[index].addEventListener('click', function (e) {
						e.preventDefault();
						e.stopPropagation();
						var ts = value[1];
						// instance, settings, toast, e
						var elements = {
							toast: $DOM.toast,
							currentButton: this,
							buttons: $DOM.buttons,
							inputs: $inputs
						}
						return ts(that, settings, elements, e);
					});
				});
			}
			$DOM.toastBody.appendChild($DOM.buttons);
		})();

		// Margin adjustments
		(function(){
			if(settings.message.length > 0 && (settings.inputs.length > 0 || settings.buttons.length > 0)) {
				$DOM.p.style.marginBottom = '0';
			}
	
			if(settings.inputs.length > 0 || settings.buttons.length > 0){
				if(settings.rtl){
					$DOM.toastTexts.style.marginLeft = '10px';
				} else {
					$DOM.toastTexts.style.marginRight = '10px';
				}
				if(settings.inputs.length > 0 && settings.buttons.length > 0){
					if(settings.rtl){
						$DOM.inputs.style.marginLeft = '8px';
					} else {
						$DOM.inputs.style.marginRight = '8px';
					}
				}
			}
		})();


		// Wrap
		(function(){
			$DOM.toastCapsule.style.visibility = 'hidden';
			setTimeout(function() {
				var H = $DOM.toast.offsetHeight;
				var style = $DOM.toast.currentStyle || window.getComputedStyle($DOM.toast);
				var marginTop = style.marginTop;
					marginTop = marginTop.split('px');
					marginTop = parseInt(marginTop[0]);
				var marginBottom = style.marginBottom;
					marginBottom = marginBottom.split('px');
					marginBottom = parseInt(marginBottom[0]);

				$DOM.toastCapsule.style.visibility = '';
				$DOM.toastCapsule.style.height = (H+marginBottom+marginTop)+'px';

				setTimeout(function() {
					$DOM.toastCapsule.style.height = 'auto';
					if(settings.target){
						$DOM.toastCapsule.style.overflow = 'visible';
					}
				}, 500);

				if(settings.timeout) {
					that.progress(settings, $DOM.toast).start();
				}
			}, 100);
		})();

		// Target
		(function(){
			var position = settings.position;

			if(settings.target){

				$DOM.wrapper = document.querySelector(settings.target);
				$DOM.wrapper.classList.add(PLUGIN_NAME + '-target');

				if(settings.targetFirst) {
					$DOM.wrapper.insertBefore($DOM.toastCapsule, $DOM.wrapper.firstChild);
				} else {
					$DOM.wrapper.appendChild($DOM.toastCapsule);
				}

			} else {

				if( POSITIONS.indexOf(settings.position) == -1 ){
					Log('Incorrect position.\nIt can be › ' + POSITIONS)
					return;
				}

				if(ISMOBILE || window.innerWidth <= MOBILEWIDTH){
					if(settings.position == 'bottomLeft' || settings.position == 'bottomRight' || settings.position == 'bottomCenter'){
						position = PLUGIN_NAME+'-wrapper-bottomCenter';
					}
					else if(settings.position == 'topLeft' || settings.position == 'topRight' || settings.position == 'topCenter'){
						position = PLUGIN_NAME+'-wrapper-topCenter';
					}
					else {
						position = PLUGIN_NAME+'-wrapper-center';
					}
				} else {
					position = PLUGIN_NAME+'-wrapper-'+position;
				}
				$DOM.wrapper = document.querySelector('.' + PLUGIN_NAME + '-wrapper.'+position);

				if(!$DOM.wrapper) {
					$DOM.wrapper = document.createElement('div');
					$DOM.wrapper.classList.add(PLUGIN_NAME + '-wrapper');
					$DOM.wrapper.classList.add(position);
					document.body.appendChild($DOM.wrapper);
				}
				if(settings.position == 'topLeft' || settings.position == 'topCenter' || settings.position == 'topRight'){
					$DOM.wrapper.insertBefore($DOM.toastCapsule, $DOM.wrapper.firstChild);
				} else {
					$DOM.wrapper.appendChild($DOM.toastCapsule);
				}
			}

			if(settings.zindex !== null && settings.zindex !== undefined && settings.zindex !== '' && !isNaN(settings.zindex)) {
				$DOM.wrapper.style.zIndex = settings.zindex;
			} else if(settings.zindex !== null && settings.zindex !== undefined && settings.zindex !== '') {
				Log('Invalid zIndex value.')
			}
		})();

		// Modal layer stack
		// Overlay toasts register as modal layers; the stack owns the shared
		// mask, Escape/Tab handling, backdrop clicks and focus restoration.
		// Non-overlay toasts are untouched and keep working in parallel.
		if(settings.overlay) {
			$DOM.toast.classList.add(PLUGIN_NAME + '-modal');
			ModalStack.register({
				ref: settings.ref,
				settings: settings,
				toast: $DOM.toast,
				prevActive: previousActiveElement
			});
		}

		// Inside animations
		(function(){
			if(settings.animateInside){
				$DOM.toast.classList.add(PLUGIN_NAME+'-animateInside');
			
				var animationTimes = [200, 100, 300];
				if(settings.transitionIn == 'bounceInLeft' || settings.transitionIn == 'bounceInRight'){
					animationTimes = [400, 200, 400];
				}

				if(settings.title.length > 0) {
					setTimeout(function(){
						$DOM.strong.classList.add('slideIn');
					}, animationTimes[0]);
				}

				if(settings.message.length > 0) {
					setTimeout(function(){
						$DOM.p.classList.add('slideIn');
					}, animationTimes[1]);
				}

				if(settings.icon || settings.iconUrl) {
					setTimeout(function(){
						$DOM.icon.classList.add('revealIn');
					}, animationTimes[2]);
				}

				var counter = 150;
				if(settings.buttons.length > 0 && $DOM.buttons) {

					setTimeout(function(){

						forEach($DOM.buttons.childNodes, function(element, index) {

							setTimeout(function(){
								element.classList.add('revealIn');
							}, counter);
							counter = counter + 150;
						});

					}, settings.inputs.length > 0 ? 150 : 0);
				}

				if(settings.inputs.length > 0 && $DOM.inputs) {
					counter = 150;
					forEach($DOM.inputs.childNodes, function(element, index) {

						setTimeout(function(){
							element.classList.add('revealIn');
						}, counter);
						counter = counter + 150;
					});
				}
			}
		})();

		if(typeof settings.onClick === 'function' && settings.onClick.length !== 0){
			$DOM.toast.addEventListener('click', function (e) {
				e.stopPropagation();
				settings.onClick.apply(null, [that, settings, $DOM.toast, e]);
			});
		}

		if(typeof settings.onOpening === 'function' && settings.onOpening.length !== 0){
			settings.onOpening.apply(null, [that, settings, $DOM.toast]);
		}

		try {
			var event = new CustomEvent(PLUGIN_NAME + '-opening', {detail: settings, bubbles: true, cancelable: true});
			document.dispatchEvent(event);
		} catch(ex){
			console.warn(ex);
		}

		setTimeout(function() {

			$DOM.toast.classList.remove(PLUGIN_NAME+'-opening');
			$DOM.toast.classList.add(PLUGIN_NAME+'-opened');

			try {
				var event = new CustomEvent(PLUGIN_NAME + '-opened', {detail: settings, bubbles: true, cancelable: true});
				document.dispatchEvent(event);
			} catch(ex){
				console.warn(ex);
			}

			if(typeof $iziToast.children[settings.ref] !== 'undefined'){
				settings.onOpened.apply(null, [that, settings, $DOM.toast]);
			}
		}, 1000);

		if(settings.drag){
			if(ACCEPTSTOUCH) {

				$DOM.toast.addEventListener('touchstart', function(e) {
					drag.startMoving(this, that, settings, e);
				}, false);

				$DOM.toast.addEventListener('touchend', function(e) {
					drag.stopMoving(this, e);
				}, false);

			} else {

				$DOM.toast.addEventListener('mousedown', function(e) {
					e.preventDefault();
					drag.startMoving(this, that, settings, e);
				}, false);

				$DOM.toast.addEventListener('mouseup', function(e) {
					e.preventDefault();
					drag.stopMoving(this, e);
				}, false);

			}
		}

		// Modal layers route Escape through the stack (only the topmost alive
		// layer reacts). Non-modal toasts keep the original per-toast keyup
		// behavior so the option still works without an overlay.
		if(settings.closeOnEscape && !settings.overlay) {

			document.addEventListener('keyup', function (evt) {
				evt = evt || window.event;
				if(evt.keyCode == 27 || evt.key === 'Escape') {
					that.hide(settings, $DOM.toast, 'esc');
				}
			});
		}

		if(settings.closeOnClick) {
			$DOM.toast.addEventListener('click', function (evt) {
				that.hide(settings, $DOM.toast, 'toast');
			});
		}

		that.toast = $DOM.toast;		
	};
	

	return $iziToast;
});