package org.slf4j;

/**
 * Minimal stand-in for the SLF4J {@code Logger} API so that this source
 * subset builds without external jars. Only the method used by
 * {@code smile.math.special.Beta} and {@code Gamma} is provided.
 */
public interface Logger {
    /**
     * Logs a message at the ERROR level.
     * @param msg the message string to be logged.
     */
    void error(String msg);
}
