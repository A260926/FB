package org.slf4j;

/**
 * Minimal stand-in for the SLF4J {@code LoggerFactory}. Returns a logger
 * that discards all messages (the same as SLF4J without a binding).
 */
public final class LoggerFactory {
    private static final Logger NOP = msg -> { };

    private LoggerFactory() {
    }

    /**
     * Returns a logger named after the given class.
     * @param clazz the class.
     * @return the logger.
     */
    public static Logger getLogger(Class<?> clazz) {
        return NOP;
    }
}
