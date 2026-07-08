<template>
	<view class="page">
		<view v-if="!loggedIn" class="login-wrap">
			<view class="login-title">智宿管家</view>
			<view class="login-subtitle">选择账号并输入对应密码</view>

			<view class="login-card">
				<view class="field-label">账号</view>
				<picker :range="accountNames" :value="selectedAccountIndex" @change="onAccountChange">
					<view class="picker-field">{{ selectedAccount.name }}</view>
				</picker>

				<view class="field-label password-label">密码</view>
				<input class="password-input" type="password" v-model="password" placeholder="请输入密码" />

				<button class="login-btn" @click="login">登录</button>
				<view v-if="loginError" class="login-error">{{ loginError }}</view>
			</view>
		</view>

		<view v-else class="control-wrap">
			<view class="header">
				<view>
					<view class="title">{{ currentAccount.name }} 控制台</view>
					<view class="subtitle">{{ currentAccount.description }}</view>
				</view>
				<button class="logout-btn" @click="logout">退出</button>
			</view>

			<view class="status-card">
				<view class="status-label">操作状态</view>
				<view class="status-value">{{ statusMessage }}</view>
				<view class="status-time">最后更新：{{ updateTime }}</view>
			</view>

			<view v-if="isAdmin" class="admin-wrap">
				<view class="panel">
					<view class="panel-title">设备数据总览</view>
					<view class="admin-device-list">
						<view v-for="device in managedDevices" :key="device" class="admin-device-card">
							<view class="admin-device-head">
								<view class="admin-device-name">{{ device }}</view>
								<view class="admin-device-time">{{ adminData[device].updateTime || '--' }}</view>
							</view>
							<view class="mini-grid">
								<view class="mini-item">
									<view class="mini-label">温度</view>
									<view class="mini-value">{{ adminData[device].temp }}°C</view>
								</view>
								<view class="mini-item">
									<view class="mini-label">湿度</view>
									<view class="mini-value">{{ adminData[device].humi }}%</view>
								</view>
							</view>
							<view class="data-text">Data：{{ adminData[device].dataValue || '暂无数据' }}</view>
							<view class="data-text">NFC：{{ adminData[device].nfcValue || '暂无数据' }}</view>
							<view class="data-text">指纹：{{ adminData[device].fingerValue || '暂无数据' }}</view>
							<view class="data-text">语音：{{ adminData[device].voiceText || '暂无数据' }}</view>
						</view>
					</view>
					<button class="refresh-btn" :disabled="loading" @click="fetchAdminData">刷新全部数据</button>
				</view>

				<view class="panel">
					<view class="panel-title">语音下发</view>
					<view class="panel-desc">选择目标设备，并向该设备下发 VoiceText。</view>

					<view class="field-label inner-label">目标设备</view>
					<picker :range="managedDevices" :value="voiceTargetIndex" @change="onVoiceTargetChange">
						<view class="picker-field compact">{{ managedDevices[voiceTargetIndex] }}</view>
					</picker>

					<view class="field-label inner-label">语音内容</view>
					<textarea class="voice-input" v-model="voiceTextInput" placeholder="请输入要发送的语音文本" />

					<button class="primary-btn voice-btn" :disabled="loading" @click="sendVoiceText">发送语音</button>
					<view class="command-hint">下发属性：VoiceText = 输入内容</view>
				</view>
			</view>

			<view v-else>
				<view class="panel">
					<view class="panel-title">基础环境</view>
					<view class="sensor-grid">
						<view class="sensor-item">
							<view class="sensor-label">温度</view>
							<view class="sensor-value">{{ temp }}<text class="unit">°C</text></view>
						</view>
						<view class="sensor-item">
							<view class="sensor-label">湿度</view>
							<view class="sensor-value">{{ humi }}<text class="unit">%</text></view>
						</view>
					</view>
					<button class="refresh-btn" :disabled="loading" @click="fetchDeviceData">刷新温湿度</button>
				</view>

				<view v-if="currentAccount.name === 'test_1'" class="panel">
					<view class="panel-title">舵机门锁</view>
					<view class="panel-desc">该设备保留舵机开门控制。</view>
					<button class="primary-btn servo-btn" :disabled="loading" @click="openServoDoor">
						{{ loading ? '发送中...' : '舵机开门' }}
					</button>
					<view class="command-hint">下发属性：NFC = DDDD</view>
				</view>

				<view v-if="currentAccount.name === 'test_2'" class="panel">
					<view class="panel-title">继电器控制</view>
					<view class="panel-desc">该设备保留两个继电器控制。</view>

					<view class="relay-list">
						<view class="relay-item">
							<view>
								<view class="relay-name">继电器 1</view>
								<view class="relay-pin">GPIO12</view>
							</view>
							<view class="relay-actions">
								<button class="relay-btn on" :disabled="loading" @click="setRelay('GPIO12', 1)">打开</button>
								<button class="relay-btn off" :disabled="loading" @click="setRelay('GPIO12', 0)">关闭</button>
							</view>
						</view>

						<view class="relay-item">
							<view>
								<view class="relay-name">继电器 2</view>
								<view class="relay-pin">GPIO15</view>
							</view>
							<view class="relay-actions">
								<button class="relay-btn on" :disabled="loading" @click="setRelay('GPIO15', 1)">打开</button>
								<button class="relay-btn off" :disabled="loading" @click="setRelay('GPIO15', 0)">关闭</button>
							</view>
						</view>
					</view>

					<view class="command-hint">下发属性：Data = GPIO12-1/0 或 GPIO15-1/0</view>
				</view>

				<view class="panel">
					<view class="panel-title">NFC 配置</view>
					<view class="panel-desc">两台设备登录后均可进行 NFC 配置。</view>
					<view class="action-grid">
						<button class="action-btn blue" :disabled="loading" @click="sendNfcCommand('AAAA', '查看 NFC')">查看 NFC</button>
						<button class="action-btn green" :disabled="loading" @click="sendNfcCommand('BBBB', '配置 NFC')">配置 NFC</button>
						<button class="action-btn red" :disabled="loading" @click="sendNfcCommand('CCCC', '删除 NFC')">删除 NFC</button>
					</view>
					<view class="data-text">{{ nfcValue || '暂无 NFC 数据' }}</view>
				</view>

				<view class="panel">
					<view class="panel-title">指纹配置</view>
					<view class="panel-desc">两台设备登录后均可进行指纹配置。</view>
					<view class="action-grid">
						<button class="action-btn purple" :disabled="loading" @click="sendFingerCommand('指纹配置')">配置指纹</button>
						<button class="action-btn blue" :disabled="loading" @click="sendFingerCommand('查看指纹')">查看指纹</button>
						<button class="action-btn orange" :disabled="loading" @click="sendFingerCommand('指纹数')">指纹数量</button>
					</view>
					<view class="data-text">{{ fingerValue || '暂无指纹数据' }}</view>
				</view>

				<view class="data-card">
					<view class="data-title">设备返回</view>
					<view class="data-text">{{ dataValue || '暂无设备返回数据' }}</view>
					<button class="refresh-btn" :disabled="loading" @click="fetchDeviceData">刷新返回数据</button>
				</view>
			</view>
		</view>
	</view>
</template>

<script>
const { createCommonToken } = require('@/key.js')

function emptyDeviceData() {
	return {
		temp: '--',
		humi: '--',
		dataValue: '',
		nfcValue: '',
		fingerValue: '',
		voiceText: '',
		updateTime: ''
	}
}

export default {
	data() {
		return {
			accounts: [
				{
					name: 'test_1',
					password: '1',
					role: 'device',
					description: '舵机门锁设备'
				},
				{
					name: 'test_2',
					password: '2',
					role: 'device',
					description: '双继电器设备'
				},
				{
					name: 'test',
					password: '888',
					role: 'admin',
					description: '管理员界面'
				}
			],
			managedDevices: ['test_1', 'test_2'],
			selectedAccountIndex: 0,
			voiceTargetIndex: 0,
			password: '',
			loggedIn: false,
			currentAccount: null,
			loginError: '',
			statusMessage: '等待操作...',
			temp: '--',
			humi: '--',
			dataValue: '',
			nfcValue: '',
			fingerValue: '',
			voiceTextInput: '',
			adminData: {
				test_1: emptyDeviceData(),
				test_2: emptyDeviceData()
			},
			updateTime: '--',
			loading: false,
			token: null
		}
	},
	computed: {
		accountNames() {
			return this.accounts.map(item => item.name)
		},
		selectedAccount() {
			return this.accounts[this.selectedAccountIndex]
		},
		isAdmin() {
			return this.currentAccount && this.currentAccount.role === 'admin'
		}
	},
	onLoad() {
		this.initToken()
		this.currentAccount = this.selectedAccount
	},
	methods: {
		initToken() {
			try {
				const params = {
					author_key: 'MWQ4ZmQ2NWJlOGQ0NDA3YTg4YzJmNmQ3ZTA5ZTM1MGM=',
					version: '2022-05-01',
					user_id: '421372'
				}
				this.token = createCommonToken(params)
			} catch (error) {
				console.error('Token 初始化失败:', error)
				this.statusMessage = '认证初始化失败'
			}
		},
		onAccountChange(event) {
			this.selectedAccountIndex = Number(event.detail.value)
			this.currentAccount = this.selectedAccount
			this.password = ''
			this.loginError = ''
		},
		onVoiceTargetChange(event) {
			this.voiceTargetIndex = Number(event.detail.value)
		},
		login() {
			const account = this.selectedAccount
			if (this.password !== account.password) {
				this.loginError = `${account.name} 密码错误`
				return
			}

			this.currentAccount = account
			this.loggedIn = true
			this.loginError = ''
			this.password = ''
			this.statusMessage = `${account.name} 登录成功`
			this.updateTime = this.getCurrentTime()

			if (this.isAdmin) {
				this.fetchAdminData()
			} else {
				this.fetchDeviceData()
			}
		},
		logout() {
			this.loggedIn = false
			this.currentAccount = this.selectedAccount
			this.statusMessage = '等待操作...'
			this.temp = '--'
			this.humi = '--'
			this.dataValue = ''
			this.nfcValue = ''
			this.fingerValue = ''
			this.voiceTextInput = ''
			this.updateTime = '--'
			this.loading = false
		},
		openServoDoor() {
			if (this.currentAccount.name !== 'test_1') return
			this.sendDesiredProperty(this.currentAccount.name, {
				NFC: 'DDDD'
			}, '舵机开门指令已发送')
		},
		setRelay(pin, state) {
			if (this.currentAccount.name !== 'test_2') return
			const command = `${pin}-${state}`
			const actionText = state === 1 ? '打开' : '关闭'
			this.sendDesiredProperty(this.currentAccount.name, {
				Data: command
			}, `${pin} ${actionText}指令已发送`)
		},
		sendNfcCommand(command, label) {
			this.sendDesiredProperty(this.currentAccount.name, {
				NFC: command
			}, `${label} 指令已发送`)
		},
		sendFingerCommand(command) {
			this.sendDesiredProperty(this.currentAccount.name, {
				Data: command
			}, `${command} 指令已发送`)
		},
		sendVoiceText() {
			const text = this.voiceTextInput.trim()
			if (!text) {
				uni.showToast({
					title: '请输入语音内容',
					icon: 'none'
				})
				return
			}

			const targetDevice = this.managedDevices[this.voiceTargetIndex]
			this.sendDesiredProperty(targetDevice, {
				VoiceText: text
			}, `已向 ${targetDevice} 发送语音`)
		},
		sendDesiredProperty(deviceName, params, successMessage) {
			if (this.loading) return
			if (!this.token) this.initToken()

			this.loading = true
			this.statusMessage = '正在发送指令...'

			uni.request({
				url: 'https://iot-api.heclouds.com/thingmodel/set-device-desired-property',
				method: 'POST',
				data: {
					product_id: 'CC3Z1xRJv3',
					device_name: deviceName,
					params
				},
				header: {
					authorization: this.token
				},
				success: (res) => {
					console.log('指令发送响应:', res)
					this.statusMessage = successMessage
					this.updateTime = this.getCurrentTime()
					uni.showToast({
						title: '指令已发送',
						icon: 'success'
					})
					setTimeout(() => {
						if (this.isAdmin) {
							this.fetchAdminData()
						} else {
							this.fetchDeviceData()
						}
					}, 1000)
				},
				fail: (err) => {
					console.error('指令发送失败:', err)
					this.statusMessage = '指令发送失败'
					uni.showToast({
						title: '指令发送失败',
						icon: 'none'
					})
				},
				complete: () => {
					this.loading = false
				}
			})
		},
		fetchDeviceData() {
			if (!this.loggedIn || this.isAdmin || !this.currentAccount) return
			this.queryDeviceData(this.currentAccount.name).then(deviceData => {
				this.temp = deviceData.temp
				this.humi = deviceData.humi
				this.dataValue = deviceData.dataValue
				this.nfcValue = deviceData.nfcValue
				this.fingerValue = deviceData.fingerValue
				this.updateTime = this.getCurrentTime()
			}).catch(err => {
				console.error('设备数据读取失败:', err)
				this.statusMessage = '设备数据读取失败'
			})
		},
		fetchAdminData() {
			if (!this.loggedIn || !this.isAdmin) return

			this.loading = true
			Promise.all(this.managedDevices.map(deviceName => {
				return this.queryDeviceData(deviceName).then(deviceData => {
					this.$set(this.adminData, deviceName, deviceData)
				})
			})).then(() => {
				this.statusMessage = '管理员数据已刷新'
				this.updateTime = this.getCurrentTime()
			}).catch(err => {
				console.error('管理员数据读取失败:', err)
				this.statusMessage = '管理员数据读取失败'
			}).finally(() => {
				this.loading = false
			})
		},
		queryDeviceData(deviceName) {
			if (!this.token) this.initToken()

			return new Promise((resolve, reject) => {
				uni.request({
					url: 'https://iot-api.heclouds.com/thingmodel/query-device-property',
					method: 'GET',
					data: {
						product_id: 'CC3Z1xRJv3',
						device_name: deviceName
					},
					header: {
						authorization: this.token
					},
					success: (res) => {
						if (res.data && res.data.code === 0 && Array.isArray(res.data.data)) {
							const valueMap = {}
							res.data.data.forEach(item => {
								valueMap[item.identifier] = item.value
							})

							resolve({
								temp: this.formatValue(valueMap.temp),
								humi: this.formatValue(valueMap.Humi),
								dataValue: this.formatValue(valueMap.Data, ''),
								nfcValue: this.formatValue(valueMap.NFC, ''),
								fingerValue: this.formatValue(valueMap.Finger, ''),
								voiceText: this.formatValue(valueMap.VoiceText, ''),
								updateTime: this.getCurrentTime()
							})
						} else {
							reject(new Error(res.data && res.data.msg ? res.data.msg : '数据格式异常'))
						}
					},
					fail: reject
				})
			})
		},
		formatValue(value, emptyValue = '--') {
			if (value === null || value === undefined || value === '') return emptyValue
			return value.toString()
		},
		getCurrentTime() {
			const now = new Date()
			const hours = now.getHours().toString().padStart(2, '0')
			const minutes = now.getMinutes().toString().padStart(2, '0')
			const seconds = now.getSeconds().toString().padStart(2, '0')
			return `${hours}:${minutes}:${seconds}`
		}
	}
}
</script>

<style>
.page {
	min-height: 100vh;
	background: #eef5f8;
	padding: 36rpx 28rpx 48rpx;
	box-sizing: border-box;
}

.login-wrap {
	min-height: calc(100vh - 84rpx);
	display: flex;
	flex-direction: column;
	justify-content: center;
}

.login-title {
	font-size: 48rpx;
	font-weight: 700;
	color: #17202a;
	text-align: center;
}

.login-subtitle {
	margin-top: 14rpx;
	font-size: 26rpx;
	color: #61707d;
	text-align: center;
}

.login-card,
.status-card,
.panel,
.data-card {
	background: #fff;
	border: 2rpx solid #d9e5ea;
	border-radius: 16rpx;
	box-shadow: 0 8rpx 24rpx rgba(31, 122, 140, 0.08);
}

.login-card {
	margin-top: 46rpx;
	padding: 34rpx;
}

.field-label {
	font-size: 26rpx;
	font-weight: 700;
	color: #17202a;
	margin-bottom: 14rpx;
}

.inner-label {
	margin-top: 24rpx;
}

.password-label {
	margin-top: 28rpx;
}

.picker-field,
.password-input {
	height: 84rpx;
	line-height: 84rpx;
	padding: 0 22rpx;
	box-sizing: border-box;
	border-radius: 12rpx;
	background: #f6fafb;
	color: #17202a;
	font-size: 30rpx;
}

.picker-field.compact {
	height: 76rpx;
	line-height: 76rpx;
	font-size: 28rpx;
}

.voice-input {
	width: 100%;
	min-height: 150rpx;
	padding: 20rpx 22rpx;
	box-sizing: border-box;
	border-radius: 12rpx;
	background: #f6fafb;
	color: #17202a;
	font-size: 28rpx;
}

.login-btn {
	margin-top: 34rpx;
	height: 86rpx;
	line-height: 86rpx;
	border-radius: 12rpx;
	background: #1f7a8c;
	color: #fff;
	font-size: 32rpx;
}

.login-error {
	margin-top: 18rpx;
	font-size: 26rpx;
	color: #c92a2a;
	text-align: center;
}

.header {
	display: flex;
	align-items: center;
	justify-content: space-between;
	gap: 24rpx;
	margin-bottom: 24rpx;
}

.title {
	font-size: 42rpx;
	font-weight: 700;
	color: #17202a;
}

.subtitle {
	margin-top: 10rpx;
	font-size: 24rpx;
	color: #61707d;
}

.logout-btn {
	width: 132rpx;
	height: 68rpx;
	line-height: 68rpx;
	border-radius: 12rpx;
	background: #fff;
	color: #17202a;
	font-size: 26rpx;
}

.status-card {
	padding: 26rpx;
	margin-bottom: 22rpx;
}

.status-label,
.panel-title,
.data-title {
	font-size: 30rpx;
	font-weight: 700;
	color: #17202a;
}

.status-value {
	margin-top: 14rpx;
	font-size: 28rpx;
	color: #3d4b55;
	word-break: break-all;
}

.status-time {
	margin-top: 16rpx;
	font-size: 24rpx;
	color: #84919a;
}

.panel,
.data-card {
	padding: 28rpx;
	margin-bottom: 22rpx;
}

.panel-desc {
	margin-top: 12rpx;
	font-size: 25rpx;
	color: #61707d;
	line-height: 1.6;
}

.sensor-grid,
.mini-grid {
	margin-top: 20rpx;
	display: grid;
	grid-template-columns: 1fr 1fr;
	gap: 18rpx;
}

.sensor-item,
.mini-item {
	padding: 24rpx 18rpx;
	border-radius: 14rpx;
	background: #f6fafb;
	text-align: center;
}

.sensor-label,
.mini-label {
	font-size: 25rpx;
	color: #61707d;
}

.sensor-value {
	margin-top: 10rpx;
	font-size: 40rpx;
	font-weight: 700;
	color: #17202a;
}

.mini-value {
	margin-top: 8rpx;
	font-size: 30rpx;
	font-weight: 700;
	color: #17202a;
}

.unit {
	margin-left: 4rpx;
	font-size: 24rpx;
	color: #84919a;
}

.primary-btn {
	margin-top: 28rpx;
	height: 96rpx;
	line-height: 96rpx;
	border-radius: 12rpx;
	color: #fff;
	font-size: 32rpx;
}

.servo-btn,
.voice-btn {
	background: #2f9e44;
}

.command-hint {
	margin-top: 18rpx;
	padding: 18rpx;
	background: #f6fafb;
	border-radius: 12rpx;
	color: #61707d;
	font-size: 24rpx;
	word-break: break-all;
}

.relay-list,
.admin-device-list {
	margin-top: 24rpx;
	display: flex;
	flex-direction: column;
	gap: 20rpx;
}

.relay-item,
.admin-device-card {
	padding: 22rpx;
	border-radius: 14rpx;
	background: #f6fafb;
}

.relay-item {
	display: flex;
	align-items: center;
	justify-content: space-between;
	gap: 18rpx;
}

.admin-device-head {
	display: flex;
	align-items: center;
	justify-content: space-between;
	gap: 18rpx;
}

.admin-device-name,
.relay-name {
	font-size: 29rpx;
	font-weight: 700;
	color: #17202a;
}

.admin-device-time,
.relay-pin {
	margin-top: 8rpx;
	font-size: 24rpx;
	color: #61707d;
}

.relay-actions,
.action-grid {
	display: flex;
	gap: 12rpx;
}

.action-grid {
	margin-top: 22rpx;
	flex-wrap: wrap;
}

.relay-btn,
.action-btn {
	height: 66rpx;
	line-height: 66rpx;
	border-radius: 10rpx;
	color: #fff;
	font-size: 26rpx;
}

.relay-btn {
	width: 112rpx;
}

.action-btn {
	flex: 1;
	min-width: 190rpx;
}

.relay-btn.on,
.action-btn.green {
	background: #2f9e44;
}

.relay-btn.off,
.action-btn.red {
	background: #c92a2a;
}

.action-btn.blue,
.refresh-btn {
	background: #1f7a8c;
}

.action-btn.purple {
	background: #5f3dc4;
}

.action-btn.orange {
	background: #f08c00;
}

.data-text {
	margin-top: 14rpx;
	min-height: 48rpx;
	padding: 18rpx;
	border-radius: 12rpx;
	background: #fff;
	font-size: 26rpx;
	color: #3d4b55;
	word-break: break-all;
}

.data-card .data-text,
.panel > .data-text {
	background: #f6fafb;
}

.refresh-btn {
	margin-top: 20rpx;
	height: 76rpx;
	line-height: 76rpx;
	border-radius: 12rpx;
	color: #fff;
	font-size: 28rpx;
}
</style>
