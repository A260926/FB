import {createLiveFeed} from './live-feed.mjs';
const output=document.querySelector('#events');
const feed=createLiveFeed({url:'/events',render(message){const line=document.createElement('li');line.textContent=message.id+': '+message.text;output.append(line);document.body.dataset.received='true';}});
document.querySelector('#close').addEventListener('click',()=>feed.destroy());
