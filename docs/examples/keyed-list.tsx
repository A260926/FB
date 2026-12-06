/* eslint-disable react/prop-types */
import React from 'react';
import Form from 'rc-field-form';

const { List, Field, useForm } = Form;

interface ConnectionRow {
  id: string;
  name: string;
  url: string;
}

const INITIAL_CONNECTIONS: ConnectionRow[] = [
  { id: 'conn-1', name: 'Primary', url: 'https://primary.example.com' },
  { id: 'conn-2', name: 'Secondary', url: 'https://secondary.example.com' },
  { id: 'conn-3', name: 'Backup', url: 'https://backup.example.com' },
];

let rowSeq = INITIAL_CONNECTIONS.length + 1;
const createRow = (): ConnectionRow => ({
  id: `conn-${rowSeq++}`,
  name: `Connection ${rowSeq - 1}`,
  url: '',
});

/** A latency-backed validator so the `validating` badge is visible. */
const checkUrl = (_rule: unknown, value: string) =>
  new Promise<void>((resolve, reject) => {
    setTimeout(() => {
      if (!value) {
        reject(new Error('URL is required'));
      } else if (!/^https?:\/\/.+/.test(value)) {
        reject(new Error('URL must start with http:// or https://'));
      } else {
        resolve();
      }
    }, 450);
  });

const badgeStyle: React.CSSProperties = {
  display: 'inline-block',
  marginLeft: 8,
  padding: '1px 8px',
  borderRadius: 10,
  fontSize: 12,
  lineHeight: '18px',
};

const RowStatus = ({ meta, rowKey, index }: { meta: any; rowKey: React.Key; index: number }) => (
  <div style={{ margin: '4px 0 0 96px', fontSize: 12 }}>
    <span style={{ color: '#888' }}>
      identity <code>{String(rowKey)}</code> · position <code>{index}</code>
    </span>
    {meta.touched && (
      <span style={{ ...badgeStyle, background: '#e6f4ff', color: '#0958d9' }}>touched</span>
    )}
    {meta.validating && (
      <span style={{ ...badgeStyle, background: '#fff7e6', color: '#d46b08' }}>validating…</span>
    )}
    {!meta.validating &&
      meta.errors.map((error: string) => (
        <span key={error} style={{ ...badgeStyle, background: '#fff1f0', color: '#cf1322' }}>
          {error}
        </span>
      ))}
    {!meta.validating &&
      meta.warnings.map((warning: string) => (
        <span key={warning} style={{ ...badgeStyle, background: '#fffbe6', color: '#d48806' }}>
          {warning}
        </span>
      ))}
  </div>
);

const KeyedListDemo = () => {
  const [form] = useForm();

  /** External reorder through `setFieldsValue` — the whole group is replaced. */
  const reverseExternally = () => {
    const current = (form.getFieldValue('connections') || []) as ConnectionRow[];
    form.setFieldsValue({ connections: [...current].reverse() });
  };

  /** External reorder through `setFieldValue` — same identity preservation. */
  const moveFirstToEndExternally = () => {
    const current = (form.getFieldValue('connections') || []) as ConnectionRow[];
    if (current.length < 2) {
      return;
    }
    form.setFieldValue('connections', [...current.slice(1), current[0]]);
  };

  const shuffleExternally = () => {
    const current = [...((form.getFieldValue('connections') || []) as ConnectionRow[])];
    for (let i = current.length - 1; i > 0; i -= 1) {
      const j = Math.floor(Math.random() * (i + 1));
      [current[i], current[j]] = [current[j], current[i]];
    }
    form.setFieldsValue({ connections: current });
  };

  return (
    <div style={{ padding: 16, fontFamily: 'sans-serif', maxWidth: 860 }}>
      <h3>Keyed Form.List（getRowKey）</h3>
      <p style={{ color: '#666' }}>
        每行用 <code>row.id</code>{' '}
        作为业务身份。外部按钮整组替换数组并调整顺序时，同一身份的行复用原来的
        key、输入框实例与校验状态；<code>name</code> 始终是当前位置的数字索引。
      </p>

      <Form
        form={form}
        initialValues={{ connections: INITIAL_CONNECTIONS }}
        onFinish={values => {
          // eslint-disable-next-line no-console
          console.log('keyed-list submit:', values);
        }}
        style={{ border: '1px solid #d9d9d9', borderRadius: 8, padding: 16 }}
      >
        <div style={{ marginBottom: 12, display: 'flex', gap: 8, flexWrap: 'wrap' }}>
          <button type="button" onClick={reverseExternally}>
            外部反转顺序（setFieldsValue）
          </button>
          <button type="button" onClick={moveFirstToEndExternally}>
            首行移到末尾（setFieldValue）
          </button>
          <button type="button" onClick={shuffleExternally}>
            外部随机重排
          </button>
        </div>

        <List name="connections" getRowKey={(row: ConnectionRow) => row.id}>
          {(fields, operations) => (
            <div>
              {fields.map(field => {
                const rowKey = field.rowKey ?? field.key;
                return (
                  <div
                    key={field.key}
                    data-row-key={String(rowKey)}
                    style={{
                      border: '1px solid #f0f0f0',
                      borderRadius: 6,
                      padding: 12,
                      marginBottom: 12,
                      background: '#fafafa',
                    }}
                  >
                    <div style={{ display: 'flex', gap: 8, alignItems: 'center' }}>
                      <strong style={{ width: 96 }}>
                        #{field.name} · {String(rowKey)}
                      </strong>
                      <Field
                        name={[field.name, 'name']}
                        rules={[{ required: true, message: '名称必填' }]}
                      >
                        {(control, meta) => (
                          <input
                            {...control}
                            aria-label={`name-${String(rowKey)}`}
                            placeholder="连接名称"
                            style={{ width: 180, padding: '4px 8px' }}
                            data-meta-touched={meta.touched ? 'true' : 'false'}
                          />
                        )}
                      </Field>
                      <Field
                        name={[field.name, 'url']}
                        rules={[{ required: true }, { validator: checkUrl }]}
                        validateTrigger={['onChange', 'onBlur']}
                      >
                        {(control, meta) => (
                          <>
                            <input
                              {...control}
                              aria-label={`url-${String(rowKey)}`}
                              placeholder="https://example.com"
                              style={{ flex: 1, padding: '4px 8px' }}
                              data-validating={meta.validating ? 'true' : 'false'}
                            />
                            <RowStatus meta={meta} rowKey={rowKey} index={field.name} />
                          </>
                        )}
                      </Field>
                      <button
                        type="button"
                        aria-label={`move-up-${String(rowKey)}`}
                        onClick={() => operations.move(field.name, field.name - 1)}
                        disabled={field.name === 0}
                      >
                        ↑
                      </button>
                      <button
                        type="button"
                        aria-label={`move-down-${String(rowKey)}`}
                        onClick={() => operations.move(field.name, field.name + 1)}
                        disabled={field.name === fields.length - 1}
                      >
                        ↓
                      </button>
                      <button
                        type="button"
                        aria-label={`remove-${String(rowKey)}`}
                        onClick={() => operations.remove(field.name)}
                      >
                        删除
                      </button>
                    </div>
                  </div>
                );
              })}

              <button type="button" onClick={() => operations.add(createRow())}>
                + 新增连接
              </button>
            </div>
          )}
        </List>

        <div style={{ marginTop: 16 }}>
          <button type="submit">提交（查看控制台 / onFinish）</button>
        </div>

        <Form.Field shouldUpdate>
          {() => (
            <pre
              data-testid="keyed-list-values"
              style={{
                marginTop: 16,
                background: '#0b1021',
                color: '#d6e2ff',
                padding: 12,
                borderRadius: 8,
                fontSize: 12,
                overflow: 'auto',
              }}
            >
              {JSON.stringify(form.getFieldsValue(true), null, 2)}
            </pre>
          )}
        </Form.Field>
      </Form>
    </div>
  );
};

export default KeyedListDemo;
