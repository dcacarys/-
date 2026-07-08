const crypto = require('crypto')

function createCommonToken(params) {
    const access_key = Buffer.from( params.author_key, "base64")

    const version = params.version
    let res = 'userid' + '/' + params.user_id
    const et = Math.ceil((Date.now() + 365 * 24 * 3600 * 1000) / 1000)   
    const method = 'sha1'

    const key = et + "\n" + method + "\n" + res + "\n" + version
    
    let sign = crypto.createHmac('sha1', access_key).update(key).digest().toString('base64')

    res = encodeURIComponent(res)
    sign = encodeURIComponent(sign)
    const token = `version=${version}&res=${res}&et=${et}&method=${method}&sign=${sign}`

    return token
}

module.exports = {
  createCommonToken
};


const accounts = [
  {username: 'user1', password: 'pass1'},
  {username: 'user2', password: 'pass2'},
  {username: 'user3', password: 'pass3'},
  {username: 'user4', password: 'pass4'},
  {username: 'user5', password: 'pass5'},
  {username: 'user6', password: 'pass6'},
  {username: 'user7', password: 'pass7'},
  {username: 'user8', password: 'pass8'},
  {username: 'user9', password: 'pass9'},
  {username: 'user10', password: 'pass10'}
];


