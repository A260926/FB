import { Properties as CSSProperties } from 'csstype';

export as namespace goober;

export interface DefaultTheme {}

export type Theme<T extends object> = keyof T extends never ? T : { theme: T };

export interface StyledFunction {
    // used when creating a styled component from a native HTML element
    <T extends keyof React.JSX.IntrinsicElements, P extends Object = {}>(
        tag: T,
        forwardRef?: ForwardRefFunction
    ): Tagged<
        React.JSX.LibraryManagedAttributes<T, React.JSX.IntrinsicElements[T]> &
            P &
            Theme<DefaultTheme>
    >;

    // used to extend other styled components. Inherits props from the extended component
    <PP extends Object = {}, P extends Object = {}>(
        tag: StyledVNode<PP>,
        forwardRef?: ForwardRefFunction
    ): Tagged<PP & P & Theme<DefaultTheme>>;

    // used when creating a component from a string (html native) but using a non HTML standard
    // component, such as when you want to style web components
    <P extends Object = {}>(tag: string): Tagged<P & Partial<React.JSX.ElementChildrenAttribute>>;

    // used to create a styled component from a JSX element (both functional and class-based)
    <T extends React.JSX.Element | React.JSX.ElementClass, P extends Object = {}>(
        tag: T,
        forwardRef?: ForwardRefFunction
    ): Tagged<P>;
}

// used when creating a styled component from a native HTML element with the babel-plugin-transform-goober parser
export type BabelPluginTransformGooberStyledFunction = {
    [T in keyof React.JSX.IntrinsicElements]: Tagged<
        React.JSX.LibraryManagedAttributes<T, React.JSX.IntrinsicElements[T]> & Theme<DefaultTheme>
    >;
};

export type ForwardRefFunction = {
    (props: any, ref: any): any;
};

export type ForwardPropsFunction = (props: object) => void;

export const styled: StyledFunction & BabelPluginTransformGooberStyledFunction;
export function setup<T>(
    val: T,
    prefixer?: (key: string, val: any) => string,
    theme?: Function,
    forwardProps?: ForwardPropsFunction
): void;
export function extractCss(target?: Element): string;
export function glob(
    tag: CSSAttribute | TemplateStringsArray | string,
    ...props: Array<string | number>
): void;
export function css(
    tag: CSSAttribute | TemplateStringsArray | string,
    ...props: Array<string | number>
): string;
export function keyframes(
    tag: CSSAttribute | TemplateStringsArray | string,
    ...props: Array<string | number>
): string;

export type StyledVNode<T> = ((props: T, ...args: any[]) => any) & {
    defaultProps?: T;
    displayName?: string;
};

export type StylesGenerator<P extends Object = {}> = (props: P) => CSSAttribute | string;

export type Tagged<P extends Object = {}> = <PP extends Object = { as?: any }>(
    tag:
        | CSSAttribute
        | (CSSAttribute | StylesGenerator<P & PP>)[]
        | TemplateStringsArray
        | string
        | StylesGenerator<P & PP>,
    ...props: Array<
        string | number | ((props: P & PP) => CSSAttribute | string | number | false | undefined)
    >
) => StyledVNode<Omit<P & PP, keyof Theme<DefaultTheme>>>;

export interface CSSAttribute extends CSSProperties {
    [key: string]: CSSAttribute | string | number | undefined | null;
}

/* ------------------------------------------------------------------ */
/* Named style sessions                                                */
/* ------------------------------------------------------------------ */

/** Attribute marking the single <style> node owned by a session. */
export const SESSION_STYLE_ATTR: 'data-goober-session';

/** Identifier grammar for session ids and layer names. */
export type StyleSessionName = string; // must match /^[A-Za-z][A-Za-z0-9_-]*$/

/** A JSON-serializable snapshot returned by {@link StyleSession.extract}. */
export interface StyleSessionSnapshot {
    kind: 'goober-style-session';
    version: 1;
    id: StyleSessionName;
    layers: StyleSessionName[];
    /** Full sheet text, including the declared `@layer` order preamble. */
    css: string;
    /** Registration manifest used to take over and verify the sheet. */
    rules: Array<{ layer: StyleSessionName; css: string }>;
}

/** The four existing entry points bound to one declared session layer. */
export interface StyleSessionLayer {
    css(
        tag: CSSAttribute | TemplateStringsArray | string | StylesGenerator<any>,
        ...props: Array<string | number | ((props: any) => CSSAttribute | string | number | false | undefined)>
    ): string;
    glob(
        tag: CSSAttribute | TemplateStringsArray | string | StylesGenerator<any>,
        ...props: Array<string | number | ((props: any) => CSSAttribute | string | number | false | undefined)>
    ): void;
    keyframes(
        tag: CSSAttribute | TemplateStringsArray | string | StylesGenerator<any>,
        ...props: Array<string | number | ((props: any) => CSSAttribute | string | number | false | undefined)>
    ): string;
    styled: StyledFunction & BabelPluginTransformGooberStyledFunction;
}

export interface StyleSession {
    /** Stable session identifier. */
    readonly id: StyleSessionName;
    /** Predeclared ordered layer names. */
    readonly layers: StyleSessionName[];
    /** The owned style node in the browser; `null` for in-memory (SSR) sheets. */
    readonly node: HTMLStyleElement | null;
    /** Returns the css/glob/keyframes/styled entry set for a declared layer. */
    layer(name: StyleSessionName): StyleSessionLayer;
    /** Reads a JSON-serializable takeover snapshot without clearing the session. */
    extract(): StyleSessionSnapshot;
}

export interface CreateStyleSessionOptions {
    /** Stable session id, matching /^[A-Za-z][A-Za-z0-9_-]*$/. */
    id: StyleSessionName;
    /** Non-empty, ordered, unique layer names (same identifier grammar). */
    layers: StyleSessionName[];
    /** Browser mount root: a Document or ShadowRoot. Omit for an in-memory SSR sheet. */
    target?: Document | ShadowRoot;
    /** Snapshot produced by another (server) session; triggers verified adoption. */
    snapshot?: StyleSessionSnapshot;
}

/**
 * Creates an isolated named style session for independently mounted,
 * on-demand components on the same page. Session identities are stable
 * across server and browser; class and animation names are isolated per
 * session; layers only affect the cascade order.
 */
export function createStyleSession(options: CreateStyleSessionOptions): StyleSession;
