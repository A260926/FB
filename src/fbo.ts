// FBO for FrameBufferObjects, used to store the render inside one or several textures.
// Supports multibuffer and depthbuffer texture, useful for deferred rendering.

import { Texture } from "./texture";
import type { GLContext } from "./types";
import {
  DEPTH_COMPONENT,
  DEPTH_STENCIL,
  DEPTH_COMPONENT16,
  DEPTH_COMPONENT24,
  DEPTH_COMPONENT32F,
  UNSIGNED_SHORT,
  UNSIGNED_INT,
  UNSIGNED_INT_24_8_WEBGL,
  FLOAT,
  RGB,
  HALF_FLOAT_OES,
} from "./constants";

/**
 * A WebGLRenderbuffer decorated by litegl with the width/height it was allocated at, so a
 * renderbuffer can be reused between FBOs.
 */
interface SizedRenderbuffer extends WebGLRenderbuffer {
  width: number;
  height: number;
}

/** Runtime constructor check kept identical to the original (`.constructor === Texture`). */
function isTexture(x: Texture | WebGLRenderbuffer | null | undefined): x is Texture {
  return !!x && x.constructor === Texture;
}

/**
 * Snapshot of every piece of GL state a {@link FBO.bindScope} frame must restore on exit, whatever
 * happened inside the callback (nested scopes, switchTo, blit resolve, a throw). In WebGL2 the read
 * and draw framebuffer bindings are independent and are stored separately so two bindings that
 * differed on entry are never collapsed to null.
 */
interface FBOFrame {
  /** context owning this frame, also used to restore the global `gl` on exit */
  gl: GLContext;
  /** global context active before the scope opened (interleaved canvases restore this, not their own) */
  previous_global_gl: GLContext | null;
  /** litegl bookkeeping FBO before the scope opened */
  previous_current: FBO | null;
  viewport: Float32Array;
  /** WebGL1 single binding / WebGL2 draw binding */
  draw_binding: WebGLFramebuffer | null;
  /** WebGL2 read binding only; null in WebGL1 */
  read_binding: WebGLFramebuffer | null;
  /** textures whose attachment flag was set on entry, restored verbatim on exit */
  attachment_flags: { texture: Texture; value: boolean }[];
  /** frame that was active when this frame opened; its FBO becomes current when this frame closes */
  parent: FBOFrame | null;
}

/**
 * FBO for FrameBufferObjects, FBOs are used to store the render inside one or several textures
 * Supports multibuffer and depthbuffer texture, useful for deferred rendering
 * @namespace GL
 * @class FBO
 * @param {Array} color_textures an array containing the color textures, if not supplied a render buffer will be used
 * @param {GL.Texture} depth_texture the depth texture, if not supplied a render buffer will be used
 * @param {Bool} stencil create a stencil buffer?
 * @constructor
 */
export class FBO {
  gl: GLContext;
  _context_id: number;

  handler: WebGLFramebuffer | null;
  width: number;
  height: number;
  color_textures: Texture[];
  depth_texture: Texture | WebGLRenderbuffer | null;
  stencil: boolean;

  _stencil_enabled: boolean;
  _num_binded_textures: number;
  order: number[] | null;

  _old_fbo_handler: WebGLFramebuffer | null;
  _old_viewport: Float32Array;

  //stack of bindScope() frames, one per nested scope inside this context
  static _scope_stacks: Map<number, FBOFrame[]> = new Map();

  //every FBO created in a context, keyed by context id, so attachment-flag snapshots also
  //cover FBOs that are only driven through the legacy bind()/unbind() API
  static _fbo_registries: Map<number, Set<FBO>> = new Map();

  _depth_renderbuffer: SizedRenderbuffer | null;
  _color_renderbuffer: SizedRenderbuffer | null;

  colorRenderbuffer: WebGLRenderbuffer | null;
  depthRenderbuffer: WebGLRenderbuffer | null;
  multi_sample: boolean;

  //WebGL 1.0 support for certaing FBOs is not very clear and can crash sometimes
  static current: FBO | null = null;
  static supported: Record<string, boolean | undefined> = {};

  constructor(
    textures?: Texture[] | null,
    depth_texture?: Texture | WebGLRenderbuffer | null,
    stencil?: boolean,
    gl?: GLContext
  ) {
    gl = gl || globalThis.gl;
    this.gl = gl;
    this._context_id = gl.context_id;

    if (textures && textures.constructor !== Array)
      throw "FBO textures must be an Array";

    this.handler = null;
    this.width = -1;
    this.height = -1;
    this.color_textures = [];
    this.depth_texture = null;
    this.stencil = !!stencil;

    this._stencil_enabled = false;
    this._num_binded_textures = 0;
    this.order = null;

    this._depth_renderbuffer = null;
    this._color_renderbuffer = null;
    this.colorRenderbuffer = null;
    this.depthRenderbuffer = null;
    this.multi_sample = false;

    //assign textures
    if ((textures && textures.length) || depth_texture)
      this.setTextures(textures ?? null, depth_texture ?? null);

    //save state
    this._old_fbo_handler = null;
    this._old_viewport = new Float32Array(4);

    //so bindScope() snapshots the attachment flags of FBOs that are only used via bind()/unbind()
    FBO._fboRegistry(gl).add(this);
  }

  /**
   * Changes the textures binded to this FBO
   * @method setTextures
   * @param {Array} color_textures an array containing the color textures, if not supplied a render buffer will be used
   * @param {GL.Texture} depth_texture the depth texture, if not supplied a render buffer will be used
   * @param {Boolean} skip_disable it doenst try to go back to the previous FBO enabled in case there was one
   */
  setTextures(
    color_textures: Texture[] | null,
    depth_texture?: Texture | WebGLRenderbuffer | null,
    skip_disable?: boolean
  ): void {
    //test depth
    if (isTexture(depth_texture)) {
      if (
        depth_texture.format !== DEPTH_COMPONENT &&
        depth_texture.format !== DEPTH_STENCIL &&
        depth_texture.format !== DEPTH_COMPONENT16 &&
        depth_texture.format !== DEPTH_COMPONENT24 &&
        depth_texture.format !== DEPTH_COMPONENT32F
      )
        throw "FBO Depth texture must be of format: gl.DEPTH_COMPONENT, gl.DEPTH_STENCIL or gl.DEPTH_COMPONENT16/24/32F (only in webgl2)";

      if (
        depth_texture.type != UNSIGNED_SHORT &&
        depth_texture.type != UNSIGNED_INT &&
        depth_texture.type != UNSIGNED_INT_24_8_WEBGL &&
        depth_texture.type != FLOAT
      )
        throw "FBO Depth texture must be of type: gl.UNSIGNED_SHORT, gl.UNSIGNED_INT, gl.UNSIGNED_INT_24_8_WEBGL";
    }

    //test if is already binded
    var same = this.depth_texture == depth_texture;
    if (same && color_textures) {
      if (color_textures.constructor !== Array)
        throw "FBO: color_textures parameter must be an array containing all the textures to be binded in the color";
      if (color_textures.length == this.color_textures.length) {
        for (var i = 0; i < color_textures.length; ++i)
          if (color_textures[i] != this.color_textures[i]) {
            same = false;
            break;
          }
      } else same = false;
    }

    if (this._stencil_enabled !== this.stencil) same = false;

    if (same) return;

    //copy textures in place
    this.color_textures.length = color_textures ? color_textures.length : 0;
    if (color_textures)
      for (var i = 0; i < color_textures.length; ++i)
        this.color_textures[i] = color_textures[i];
    this.depth_texture = depth_texture ?? null;

    //update GPU FBO
    this.update(skip_disable);
  }

  /**
   * Updates the FBO with the new set of textures and buffers
   * @method update
   * @param {Boolean} skip_disable it doenst try to go back to the previous FBO enabled in case there was one
   */
  update(skip_disable?: boolean): void {
    //save state to restore afterwards
    this._old_fbo_handler = gl.getParameter(gl.FRAMEBUFFER_BINDING) as WebGLFramebuffer | null;

    if (!this.handler) this.handler = gl.createFramebuffer();

    var w = -1,
      h = -1,
      type: number | null = null,
      format: number | null = null;

    var color_textures = this.color_textures;
    var depth_texture = this.depth_texture;

    //compute the W and H (and check they have the same size)
    if (color_textures && color_textures.length)
      for (var i = 0; i < color_textures.length; i++) {
        var t = color_textures[i];
        if (t.constructor !== Texture)
          throw "FBO can only bind instances of GL.Texture";
        if (w == -1) w = t.width;
        else if (w != t.width) throw "Cannot bind textures with different dimensions";
        if (h == -1) h = t.height;
        else if (h != t.height) throw "Cannot bind textures with different dimensions";
        if (type == null) {
          //first one defines the type: UNSIGNED_BYTE, etc
          type = t.type;
          format = t.format;
        } else if (type != t.type)
          throw "Cannot bind textures to a FBO with different pixel formats";
        if (t.texture_type != gl.TEXTURE_2D) throw "Cannot bind a Cubemap to a FBO";
      }
    else {
      var depth_size = depth_texture as Texture | SizedRenderbuffer;
      w = depth_size.width;
      h = depth_size.height;
    }

    this.width = w;
    this.height = h;

    gl.bindFramebuffer(gl.FRAMEBUFFER, this.handler);

    //draw_buffers allow to have more than one color texture binded in a FBO
    var ext = gl.extensions.WEBGL_draw_buffers;
    if (gl.webgl_version == 1 && !ext && color_textures && color_textures.length > 1)
      throw "Rendering to several textures not supported by your browser";

    var target = gl.webgl_version == 1 ? gl.FRAMEBUFFER : gl.DRAW_FRAMEBUFFER;

    //detach anything bindede
    gl.framebufferRenderbuffer(target, gl.DEPTH_ATTACHMENT, gl.RENDERBUFFER, null);
    gl.framebufferRenderbuffer(target, gl.DEPTH_STENCIL_ATTACHMENT, gl.RENDERBUFFER, null);
    //detach color too?

    //bind a buffer for the depth
    if (isTexture(depth_texture)) {
      if (gl.webgl_version == 1 && !gl.extensions.WEBGL_depth_texture)
        throw "Rendering to depth texture not supported by your browser";

      if (this.stencil && depth_texture.format !== gl.DEPTH_STENCIL)
        console.warn("Stencil cannot be enabled if there is a depth texture with a DEPTH_STENCIL format");

      if (depth_texture.format == gl.DEPTH_STENCIL)
        gl.framebufferTexture2D(target, gl.DEPTH_STENCIL_ATTACHMENT, gl.TEXTURE_2D, depth_texture.handler, 0);
      else
        gl.framebufferTexture2D(target, gl.DEPTH_ATTACHMENT, gl.TEXTURE_2D, depth_texture.handler, 0);
    } //create a renderbuffer to store depth
    else {
      var depth_renderbuffer: SizedRenderbuffer;

      //allows to reuse a renderbuffer between FBOs
      if (
        depth_texture &&
        depth_texture.constructor === WebGLRenderbuffer &&
        (depth_texture as SizedRenderbuffer).width == w &&
        (depth_texture as SizedRenderbuffer).height == h
      )
        depth_renderbuffer = this._depth_renderbuffer = depth_texture as SizedRenderbuffer;
      else {
        //create one
        depth_renderbuffer = this._depth_renderbuffer =
          this._depth_renderbuffer || (gl.createRenderbuffer() as SizedRenderbuffer);
        depth_renderbuffer.width = w;
        depth_renderbuffer.height = h;
      }

      gl.bindRenderbuffer(gl.RENDERBUFFER, depth_renderbuffer);
      if (this.stencil) {
        gl.renderbufferStorage(gl.RENDERBUFFER, gl.DEPTH_STENCIL, w, h);
        gl.framebufferRenderbuffer(target, gl.DEPTH_STENCIL_ATTACHMENT, gl.RENDERBUFFER, depth_renderbuffer);
      } else {
        gl.renderbufferStorage(gl.RENDERBUFFER, gl.DEPTH_COMPONENT16, w, h);
        gl.framebufferRenderbuffer(target, gl.DEPTH_ATTACHMENT, gl.RENDERBUFFER, depth_renderbuffer);
      }
    }

    //bind buffers for the colors
    if (color_textures && color_textures.length) {
      this.order = []; //draw_buffers request the use of an array with the order of the attachments
      for (var i = 0; i < color_textures.length; i++) {
        var t = color_textures[i];

        //not a bug, gl.COLOR_ATTACHMENT0 + i because COLOR_ATTACHMENT is sequential numbers
        gl.framebufferTexture2D(target, gl.COLOR_ATTACHMENT0 + i, gl.TEXTURE_2D, t.handler, 0);
        this.order.push(gl.COLOR_ATTACHMENT0 + i);
      }
    } //create renderbuffer to store color
    else {
      var color_renderbuffer: SizedRenderbuffer = (this._color_renderbuffer =
        this._color_renderbuffer || (gl.createRenderbuffer() as SizedRenderbuffer));
      color_renderbuffer.width = w;
      color_renderbuffer.height = h;
      gl.bindRenderbuffer(gl.RENDERBUFFER, color_renderbuffer);
      gl.renderbufferStorage(gl.RENDERBUFFER, gl.RGBA4, w, h);
      gl.framebufferRenderbuffer(target, gl.COLOR_ATTACHMENT0, gl.RENDERBUFFER, color_renderbuffer);
    }

    //detach old ones (only if is reusing a FBO with a different set of textures)
    var num = color_textures ? color_textures.length : 0;
    for (var i = num; i < this._num_binded_textures; ++i)
      gl.framebufferTexture2D(target, gl.COLOR_ATTACHMENT0 + i, gl.TEXTURE_2D, null, 0);
    this._num_binded_textures = num;

    this._stencil_enabled = this.stencil;

    /* does not work, must be used with the depth_stencil
    if(this.stencil && !depth_texture)
    {
      var stencil_buffer = this._stencil_buffer = this._stencil_buffer || gl.createRenderbuffer();
      stencil_buffer.width = w;
      stencil_buffer.height = h;
      gl.bindRenderbuffer( gl.RENDERBUFFER, stencil_buffer );
      gl.renderbufferStorage( gl.RENDERBUFFER, gl.STENCIL_INDEX8, w, h);
      gl.framebufferRenderbuffer( gl.FRAMEBUFFER, gl.STENCIL_ATTACHMENT, gl.RENDERBUFFER, stencil_buffer );
      this._stencil_enabled = true;
    }
    else
    {
      this._stencil_buffer = null;
      this._stencil_enabled = false;
    }
    */

    //when using more than one texture you need to use the multidraw extension
    if (color_textures && color_textures.length > 1) {
      if (ext) ext.drawBuffersWEBGL(this.order as number[]);
      else gl.drawBuffers(this.order as number[]);
    }

    //check completion
    var complete = gl.checkFramebufferStatus(target);
    if (complete !== gl.FRAMEBUFFER_COMPLETE) {
      //36054: GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT
      if (format == RGB && (type == FLOAT || type == HALF_FLOAT_OES))
        console.error("Tip: Firefox does not support RGB channel float/half_float textures, you must use RGBA");
      throw "FBO not complete: " + complete;
    }

    //restore state
    gl.bindTexture(gl.TEXTURE_2D, null);
    gl.bindRenderbuffer(gl.RENDERBUFFER, null);
    if (!skip_disable) gl.bindFramebuffer(target, this._old_fbo_handler);
  }

  /**
   * Enables this FBO (from now on all the render will be stored in the textures attached to this FBO)
   * It stores the previous viewport to restore it afterwards, and changes it to full FBO size
   * @method bind
   * @param {boolean} keep_old keeps the previous FBO is one was attached to restore it afterwards
   */
  bind(keep_old?: boolean): void {
    if (this.multi_sample) {
      this._old_fbo_handler = gl.getParameter(gl.FRAMEBUFFER_BINDING) as WebGLFramebuffer | null;
      this._old_viewport.set(gl.viewport_data);
      gl.bindFramebuffer(gl.FRAMEBUFFER, this.handler);
      gl.framebufferRenderbuffer(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.RENDERBUFFER, this.colorRenderbuffer);
      gl.framebufferRenderbuffer(gl.FRAMEBUFFER, gl.DEPTH_ATTACHMENT, gl.RENDERBUFFER, this.depthRenderbuffer);
      gl.viewport(0, 0, this.width, this.height);
      FBO.current = this;
      return;
    }

    if (!this.color_textures.length && !this.depth_texture)
      throw "FBO: no textures attached to FBO";
    this._old_viewport.set(gl.viewport_data);

    if (keep_old)
      this._old_fbo_handler = gl.getParameter(gl.FRAMEBUFFER_BINDING) as WebGLFramebuffer | null;
    else this._old_fbo_handler = null;

    if (this._old_fbo_handler != this.handler)
      gl.bindFramebuffer(gl.FRAMEBUFFER, this.handler);

    //mark them as in use in the FBO
    for (var i = 0; i < this.color_textures.length; ++i)
      this.color_textures[i]._in_current_fbo = true;
    if (isTexture(this.depth_texture)) this.depth_texture._in_current_fbo = true;

    gl.viewport(0, 0, this.width, this.height);
    FBO.current = this;
  }

  /**
   * Disables this FBO, if it was binded with keep_old then the old FBO is enabled, otherwise it will render to the screen
   * Restores viewport to previous
   * @method unbind
   */
  unbind(): void {
    gl.bindFramebuffer(gl.FRAMEBUFFER, this._old_fbo_handler);
    this._old_fbo_handler = null;
    gl.setViewport(this._old_viewport);

    //mark the textures as no longer in use
    for (var i = 0; i < this.color_textures.length; ++i)
      this.color_textures[i]._in_current_fbo = false;
    if (isTexture(this.depth_texture)) this.depth_texture._in_current_fbo = false;
    FBO.current = null;
  }

  //binds another FBO without switch back to previous (faster)
  switchTo(next_fbo: FBO): void {
    next_fbo._old_fbo_handler = this._old_fbo_handler;
    next_fbo._old_viewport.set(this._old_viewport);
    gl.bindFramebuffer(gl.FRAMEBUFFER, next_fbo.handler);
    this._old_fbo_handler = null;
    gl.viewport(0, 0, this.width, this.height);

    //mark the textures as no longer in use
    for (var i = 0; i < this.color_textures.length; ++i)
      this.color_textures[i]._in_current_fbo = false;
    if (isTexture(this.depth_texture)) this.depth_texture._in_current_fbo = false;

    //mark them as in use in the FBO
    for (var i = 0; i < next_fbo.color_textures.length; ++i)
      next_fbo.color_textures[i]._in_current_fbo = true;
    if (isTexture(next_fbo.depth_texture)) next_fbo.depth_texture._in_current_fbo = true;

    FBO.current = next_fbo;
  }

  // --- scoped binding -------------------------------------------------------

  /** Stack of open scope frames for one context (its context id). */
  protected static _scopeStack(context_id: number): FBOFrame[] {
    let stack = FBO._scope_stacks.get(context_id);
    if (!stack) FBO._scope_stacks.set(context_id, (stack = []));
    return stack;
  }

  /** Innermost open scope frame in this context, or null when no scope is active. */
  protected static _activeScope(gl: GLContext): FBOFrame | null {
    const stack = FBO._scope_stacks.get(gl.context_id);
    return stack && stack.length ? stack[stack.length - 1] : null;
  }

  /** The FBO a frame renders into. */
  protected static _frameTarget(frame: FBOFrame): FBO {
    return (frame as FBOFrame & { target: FBO }).target;
  }

  /**
   * Runs `callback` with this FBO bound as the render target of its own context and restores the
   * previous state afterwards even if the callback throws. Unlike bind/unbind it is exception-safe,
   * keeps one stack per context (so two interleaved canvases never restore each other's bindings),
   * and in WebGL2 restores READ_FRAMEBUFFER and DRAW_FRAMEBUFFER independently.
   *
   * Inside the callback nested scopes are supported: binding the same FBO again or using
   * {@link FBO.switchInScope} / {@link FBO.switchTo} to another FBO is allowed, and when the inner
   * scope closes the outer scope keeps working with its original FBO, viewport and attachment flags.
   * The scope is synchronous: state is restored when the callback returns, so an async callback that
   * outlives it is not supported.
   * @method bindScope
   * @param callback render code executed while this FBO is bound
   * @return whatever the callback returned
   */
  bindScope<T>(callback: () => T): T {
    const gl = this.gl;
    const stack = FBO._scopeStack(gl.context_id);
    const parent = stack.length ? stack[stack.length - 1] : null;

    //capture every piece of state that must be restored verbatim on exit
    const frame: FBOFrame & { target: FBO } = {
      gl,
      previous_global_gl: globalThis.gl,
      previous_current: FBO.current,
      viewport: Float32Array.from(gl.viewport_data),
      draw_binding: gl.getParameter(
        gl.webgl_version === 2 ? gl.DRAW_FRAMEBUFFER_BINDING : gl.FRAMEBUFFER_BINDING
      ) as WebGLFramebuffer | null,
      read_binding:
        gl.webgl_version === 2
          ? (gl.getParameter(gl.READ_FRAMEBUFFER_BINDING) as WebGLFramebuffer | null)
          : null,
      attachment_flags: FBO._captureAttachmentFlags(gl),
      parent,
      target: this,
    };
    stack.push(frame);

    //the scope always runs on the FBO's own context, restored on exit even on throw
    globalThis.gl = gl;

    try {
      if (!this.color_textures.length && !this.depth_texture)
        throw "FBO: no textures attached to FBO";

      if (gl.webgl_version === 2) {
        gl.bindFramebuffer(gl.DRAW_FRAMEBUFFER, this.handler);
        gl.bindFramebuffer(gl.READ_FRAMEBUFFER, this.handler);
      } else {
        gl.bindFramebuffer(gl.FRAMEBUFFER, this.handler);
      }

      //mark attachments as in use only for the lifetime of this frame
      this._markAttachments(true);
      gl.viewport(0, 0, this.width, this.height);
      FBO.current = this;

      return callback();
    } finally {
      //whatever the callback last bound (a switchTo, a resolve, a nested scope), restore verbatim:
      //two bindings that differed on entry are never collapsed to null
      if (gl.webgl_version === 2) {
        gl.bindFramebuffer(gl.DRAW_FRAMEBUFFER, frame.draw_binding);
        gl.bindFramebuffer(gl.READ_FRAMEBUFFER, frame.read_binding);
      } else {
        gl.bindFramebuffer(gl.FRAMEBUFFER, frame.draw_binding);
      }
      gl.setViewport(frame.viewport);
      FBO._restoreAttachmentFlags(frame.attachment_flags);

      //hand the outer scope back exactly the FBO it had active; outside any scope use its snapshot
      FBO.current = parent ? FBO._frameTarget(parent) : frame.previous_current;

      stack.pop();
      globalThis.gl = frame.previous_global_gl as GLContext;
    }
  }

  /**
   * Runs `callback` rendering into `next_fbo` while staying inside this FBO's scope: implemented as a
   * nested scope, so when the callback returns this FBO is bound again with its viewport and flags.
   * The scope-aware counterpart of {@link FBO.switchTo}.
   * @method switchInScope
   * @param next_fbo FBO of the same context to render into until the callback returns
   * @param callback render code executed while next_fbo is bound
   * @return whatever the callback returned
   */
  switchInScope<T>(next_fbo: FBO, callback: () => T): T {
    const gl = this.gl;
    if (next_fbo.gl !== gl) throw "FBO.switchInScope: target FBO belongs to another GL context";
    const frame = FBO._activeScope(gl);
    if (!frame || FBO._frameTarget(frame) !== this)
      throw "FBO.switchInScope: must be called from the FBO owning the active scope";

    return next_fbo.bindScope(callback);
  }

  /** Copies the current attachment flag of every texture attached to any FBO of this context. */
  protected static _captureAttachmentFlags(gl: GLContext): { texture: Texture; value: boolean }[] {
    const saved: { texture: Texture; value: boolean }[] = [];
    for (const fbo of FBO._fboRegistry(gl))
      for (const texture of FBO._attachmentTextures(fbo))
        saved.push({ texture, value: !!texture._in_current_fbo });
    return saved;
  }

  /** Restores attachment flags exactly as they were when a scope frame opened. */
  protected static _restoreAttachmentFlags(saved: { texture: Texture; value: boolean }[]): void {
    for (const entry of saved) entry.texture._in_current_fbo = entry.value;
  }

  /** All FBOs created in this context, so snapshots cover FBOs used only via bind()/unbind(). */
  protected static _fboRegistry(gl: GLContext): Set<FBO> {
    let registry = FBO._fbo_registries.get(gl.context_id);
    if (!registry) FBO._fbo_registries.set(gl.context_id, (registry = new Set()));
    return registry;
  }

  /** Color and depth textures attached to this FBO (renderbuffers excluded). */
  protected static _attachmentTextures(fbo: FBO): Texture[] {
    const textures: Texture[] = [];
    for (const texture of fbo.color_textures) textures.push(texture);
    if (isTexture(fbo.depth_texture)) textures.push(fbo.depth_texture);
    return textures;
  }

  /** Sets the attachment occupation flag on this FBO textures. */
  protected _markAttachments(in_use: boolean): void {
    for (const texture of FBO._attachmentTextures(this)) texture._in_current_fbo = in_use;
  }

  delete(): void {
    gl.deleteFramebuffer(this.handler);
    this.handler = null;
  }

  //type: gl.FLOAT, format: gl.RGBA
  static testSupport(type: number, format: number): boolean {
    var name = type + ":" + format;
    if (FBO.supported[name] != null) return FBO.supported[name] as boolean;

    var tex = new Texture(1, 1, { format: format, type: type });
    try {
      var fbo = new FBO([tex]);
    } catch {
      var GL_reverse = (globalThis as unknown as { GL?: { reverse?: Record<number, string> } }).GL
        ?.reverse;
      console.warn(
        "This browser WEBGL implementation doesn't support this FBO format: " +
          (GL_reverse ? GL_reverse[type] : type) +
          " " +
          (GL_reverse ? GL_reverse[format] : format)
      );
      return (FBO.supported[name] = false);
    }
    FBO.supported[name] = true;
    return true;
  }

  toSingle(index?: number): void {
    index = index || 0;
    if (this.color_textures.length < 2) return; //nothing to do
    var order = this.order;
    if (!order) return;
    var ext = gl.extensions.WEBGL_draw_buffers;
    if (ext) ext.drawBuffersWEBGL([order[index]]);
    else gl.drawBuffers([order[index]]);
  }

  toMulti(): void {
    if (this.color_textures.length < 2) return; //nothing to do
    var order = this.order;
    if (!order) return;
    var ext = gl.extensions.WEBGL_draw_buffers;
    if (ext) ext.drawBuffersWEBGL(order);
    else gl.drawBuffers(order);
  }

  //clears only the secondary buffers (not the main one)
  clearSecondary(color: NumberArray): void {
    var order = this.order;
    if (!order || order.length < 2) return;

    var ext = gl.extensions.WEBGL_draw_buffers;
    var new_order: number[] = [gl.NONE];
    for (var i = 1; i < order.length; ++i) new_order.push(order[i]);
    if (ext) ext.drawBuffersWEBGL(new_order);
    else gl.drawBuffers(new_order);
    gl.clearColor(color[0], color[1], color[2], color[3]);
    gl.clear(gl.COLOR_BUFFER_BIT);

    if (ext) ext.drawBuffersWEBGL(order);
    else gl.drawBuffers(order);
  }

  //WebGL 2

  //allows to render to a FBO that will be multisampled
  makeMultiSample(
    width: number,
    height: number,
    samples?: number,
    options?: { format?: number }
  ): void {
    if (this.gl.webgl_version == 1) throw "cannot use makeMultiSample in webgl 1.0";

    this.width = width;
    this.height = height;
    samples = samples || 4;
    options = options || {};
    var format = options.format || gl.RGBA8;
    var depth_format = gl.DEPTH_COMPONENT16;

    this._old_fbo_handler = gl.getParameter(gl.FRAMEBUFFER_BINDING) as WebGLFramebuffer | null;

    this.handler = gl.createFramebuffer();
    gl.bindFramebuffer(gl.FRAMEBUFFER, this.handler);

    this.colorRenderbuffer = gl.createRenderbuffer();
    gl.bindRenderbuffer(gl.RENDERBUFFER, this.colorRenderbuffer);
    gl.renderbufferStorageMultisample(gl.RENDERBUFFER, samples, format, this.width, this.height);

    this.depthRenderbuffer = gl.createRenderbuffer();
    gl.bindRenderbuffer(gl.RENDERBUFFER, this.depthRenderbuffer);
    gl.renderbufferStorageMultisample(gl.RENDERBUFFER, samples, depth_format, this.width, this.height);

    gl.bindFramebuffer(gl.FRAMEBUFFER, this.handler);
    gl.framebufferRenderbuffer(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.RENDERBUFFER, this.colorRenderbuffer);
    gl.framebufferRenderbuffer(gl.FRAMEBUFFER, gl.DEPTH_ATTACHMENT, gl.RENDERBUFFER, this.depthRenderbuffer);

    gl.bindFramebuffer(gl.FRAMEBUFFER, this._old_fbo_handler);
    this._old_fbo_handler = null;

    this.multi_sample = true;
  }

  blitMultisample(fbo: FBO): void {
    if (!fbo || fbo.constructor !== FBO) throw "parameter must be GL.FBO";

    gl.bindFramebuffer(gl.READ_FRAMEBUFFER, this.handler);
    gl.bindFramebuffer(gl.DRAW_FRAMEBUFFER, fbo.handler);

    gl.blitFramebuffer(
      0,
      0,
      this.width,
      this.height,
      0,
      0,
      this.width,
      this.height,
      gl.COLOR_BUFFER_BIT,
      gl.LINEAR
    );

    gl.bindFramebuffer(gl.READ_FRAMEBUFFER, null);
    gl.bindFramebuffer(gl.DRAW_FRAMEBUFFER, null);

    gl.bindFramebuffer(gl.FRAMEBUFFER, this._old_fbo_handler);
    this._old_fbo_handler = null;
    gl.setViewport(this._old_viewport);
  }
}
