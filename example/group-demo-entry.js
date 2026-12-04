import React from 'react';
import ReactDOM from 'react-dom';
import {CollapseGroupDemo, CollapseGroupTwoLayerDemo} from './App/CollapseGroupDemo';
import './reset.css';
import './app.css';


const root = document.createElement('div');
root.id = 'group-demo-root';
document.body.appendChild(root);

ReactDOM.render(
  React.createElement(
    'div',
    {className: 'app'},
    React.createElement('h1', null, 'react-collapse — CollapseGroup browser check'),
    React.createElement('section', {className: 'section'}, React.createElement(CollapseGroupDemo)),
    React.createElement('section', {className: 'section'}, React.createElement(CollapseGroupTwoLayerDemo))
  ),
  root
);
