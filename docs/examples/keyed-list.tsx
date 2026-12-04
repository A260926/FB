/* eslint-disable react/prop-types */

import React from 'react';
import Form from 'rc-field-form';
import Input from './components/Input';
import LabelField from './components/LabelField';

const { List, useForm } = Form;

interface Connection {
  id: string;
  name: string;
  host: string;
}

let idSeed = 0;
const createConnection = (name: string): Connection => {
  idSeed += 1;
  return { id: `conn-${idSeed}`, name, host: '' };
};

// Fake remote check to show per-row async validating state
const checkHost = {
  validator: async (_: any, value: string) => {
    await new Promise(resolve => {
      setTimeout(resolve, 600);
    });
    if (!value) {
      throw new Error('Host is required');
    }
    if (!/^[a-z0-9.-]+$/.test(value)) {
      throw new Error('Host looks invalid');
    }
  },
};

const Demo = () => {
  const [form] = useForm();

  return (
    <div>
      <h3>Keyed List of Form</h3>
      <p>
        With <code>getRowKey</code>, each row gets a business identity. Reordering the list
        externally keeps every row&apos;s <code>field.key</code>, component instance, meta (touched
        / errors / validating) and input focus with its identity, while <code>name</code> always
        stays the current index.
      </p>

      <Form
        form={form}
        style={{ border: '1px solid red', padding: 15 }}
        initialValues={{
          connections: [createConnection('alpha'), createConnection('beta')],
        }}
      >
        <List name="connections" getRowKey={(row: Connection) => row.id}>
          {(fields, { add, remove, move }, { errors }) => (
            <div>
              <h4>List of `connections`</h4>
              {fields.map((field, index) => {
                const rowId = form.getFieldValue(['connections', field.name, 'id']);
                return (
                  <div
                    key={field.key}
                    style={{ border: '1px solid #999', marginBottom: 8, padding: 8 }}
                  >
                    {/* Register `id` so it shows up in `getFieldsValue` / submit */}
                    <Form.Field name={[field.name, 'id']}>
                      <input type="hidden" />
                    </Form.Field>

                    <div style={{ marginBottom: 8, color: '#666' }}>
                      id: <strong>{rowId}</strong> | field.key: {field.key} | index: {index}
                    </div>

                    <LabelField
                      name={[field.name, 'name']}
                      label="name"
                      rules={[{ required: true, message: 'Name is required' }]}
                    >
                      <Input />
                    </LabelField>

                    <LabelField name={[field.name, 'host']} label="host" rules={[checkHost]}>
                      <Input />
                    </LabelField>

                    <button type="button" onClick={() => remove(index)}>
                      Remove
                    </button>
                    <button
                      type="button"
                      disabled={index === 0}
                      onClick={() => move(index, index - 1)}
                    >
                      Move Up
                    </button>
                  </div>
                );
              })}

              <ul>
                {errors.map(err => (
                  <li key={err}>{err}</li>
                ))}
              </ul>

              <button
                type="button"
                onClick={() => {
                  add(createConnection(`conn-${fields.length + 1}`));
                }}
              >
                + New Connection
              </button>
            </div>
          )}
        </List>

        <h4>Current Values</h4>
        <Form.Field shouldUpdate>
          {() => (
            <pre style={{ background: '#f5f5f5', padding: 8 }}>
              {JSON.stringify(form.getFieldsValue(), null, 2)}
            </pre>
          )}
        </Form.Field>
      </Form>

      <div style={{ border: '1px solid #000', padding: 15 }}>
        <h4>Out Of Form</h4>
        <button
          type="button"
          onClick={() => {
            const list = form.getFieldValue('connections') || [];
            // External reorder: row state follows the identity, not the index
            form.setFieldValue('connections', [...list].reverse());
          }}
        >
          Reverse Externally
        </button>

        <button
          type="button"
          onClick={() => {
            const list = [...(form.getFieldValue('connections') || [])];
            form.setFieldsValue({ connections: list.reverse() });
          }}
        >
          Reverse by setFieldsValue
        </button>

        <button
          type="button"
          onClick={() => {
            console.log('connections:', form.getFieldsValue().connections);
          }}
        >
          Log Current Values
        </button>
      </div>
    </div>
  );
};

export default Demo;
